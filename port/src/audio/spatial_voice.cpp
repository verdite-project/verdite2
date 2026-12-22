#include <kf/audio/spatial_voice.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kf {
namespace {
constexpr float rate_hz = mixer_rate_hz;
constexpr float smoothing_s = 0.015f;
constexpr float rear_cutoff_hz = 2500;
constexpr float quietest = 1e-12f; // below this a filter's memory is zero, not a slow denormal

// The head as a sphere (Brown and Duda, 1998), its shelf's corner at 2c/a,
// through the bilinear transform.
constexpr float head_radius_m = 0.0875f, sound_m_per_s = 343;
constexpr float corner = 2 * sound_m_per_s / head_radius_m;
constexpr float bilinear = 2 * rate_hz;
constexpr float corner_part = corner / (corner + bilinear);
constexpr float bilinear_part = bilinear / (corner + bilinear);

const float smoothing = 1 - std::exp(-1 / (smoothing_s * rate_hz));
const float rear_follow = 1 - std::exp(-2 * std::numbers::pi_v<float> * rear_cutoff_hz / rate_hz);

void approach(float &now, float target) { now += (target - now) * smoothing; }

void approach(EarTarget &now, const EarTarget &target) {
    approach(now.level, target.level);
    approach(now.delay_frames, target.delay_frames);
    approach(now.shelf, target.shelf);
}
} // namespace

void SpatialVoice::approach_target() {
    approach(now_.left, target_.left);
    approach(now_.right, target_.right);
    approach(now_.rear, target_.rear);
}

// Catmull-Rom between the samples either side of the delay. A frame of latency
// makes sure the newer neighbour exists.
float SpatialVoice::delayed(float delay_frames) const {
    constexpr std::size_t longest_frames = ring_length / 2 - 3;
    const float delay = std::clamp(delay_frames, 0.0f, static_cast<float>(longest_frames)) + 1;
    const auto whole = static_cast<std::size_t>(delay);
    const float t = delay - static_cast<float>(whole);
    const auto back = [&](std::size_t frames) { return ring_[(position_ + ring_length - frames) % ring_length]; };
    const float newer = back(whole - 1), here = back(whole), older = back(whole + 1), oldest = back(whole + 2);
    const float slope = 0.5f * (older - newer);
    const float square = newer - 2.5f * here + 2 * older - 0.5f * oldest;
    const float cube = 0.5f * (oldest - newer) + 1.5f * (here - older);
    return ((cube * t + square) * t + slope) * t + here;
}

float SpatialVoice::shadowed(Shelf &state, float sample, float gain) {
    const float output = (corner_part + gain * bilinear_part) * sample +
                         (corner_part - gain * bilinear_part) * state.input -
                         (corner_part - bilinear_part) * state.output;
    state.input = sample;
    state.output = std::abs(output) < quietest ? 0 : output;
    return output;
}

StereoFrame SpatialVoice::process(float sample) {
    approach_target();
    low_passed_ += (sample - low_passed_) * rear_follow;
    position_ = (position_ + 1) % ring_length;
    ring_[position_] = sample - now_.rear * (sample - low_passed_);
    return {shadowed(left_, delayed(now_.left.delay_frames), now_.left.shelf) * now_.left.level,
            shadowed(right_, delayed(now_.right.delay_frames), now_.right.shelf) * now_.right.level};
}
} // namespace kf
