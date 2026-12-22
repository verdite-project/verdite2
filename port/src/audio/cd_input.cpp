#include <kf/audio/cd_input.h>

#include <kf/audio/note.h>

#include <algorithm>

namespace kf {
namespace {
constexpr std::size_t ring_frames = std::size_t{1} << 17; // 3.5 s at 37800 Hz
constexpr std::size_t start_frames = 1024;                // queued before the first is played
constexpr unsigned hold_frames = 8192;                    // a dry queue fades this long, then stops
constexpr float pcm16_scale = 32768.0f;

void push(std::array<s16, interpolation_taps> &window, s16 sample) {
    std::shift_left(window.begin(), window.end(), 1);
    window.back() = sample;
}

s16 faded(s16 sample) { return static_cast<s16>(sample * 31 / 32); }

float between(Interpolation kind, const std::array<s16, interpolation_taps> &window, double position) {
    if (kind == Interpolation::gaussian) {
        const float older = window[interpolation_taps - 2], newer = window[interpolation_taps - 1];
        return (older + (newer - older) * static_cast<float>(position)) / pcm16_scale;
    }
    const auto phase = std::min(static_cast<unsigned>(position * interpolation_phases), interpolation_phases - 1);
    return static_cast<float>(interpolate(kind, window, phase, pitch_unity)) / pcm16_scale;
}
} // namespace

CdInput::CdInput() : ring_(ring_frames) {}

void CdInput::queue(std::span<const s16> samples, unsigned channels, unsigned rate_hz) {
    if (channels == 0 || channels > 2 || rate_hz == 0 || rate_hz > mixer_rate_hz)
        return;
    rate_hz_ = rate_hz;
    for (std::size_t i = 0; i + channels <= samples.size(); i += channels) {
        ring_[(first_ + queued_) % ring_.size()] = {samples[i], samples[i + channels - 1]};
        if (queued_ < ring_.size())
            ++queued_;
        else
            first_ = (first_ + 1) % ring_.size();
    }
    playing_ = playing_ || queued_ >= start_frames;
}

void CdInput::clear() {
    first_ = queued_ = 0;
    left_ = right_ = {};
    position_ = 0;
    held_ = 0;
    playing_ = false;
}

void CdInput::advance() {
    if (queued_ > 0) {
        const Sample sample = ring_[first_];
        first_ = (first_ + 1) % ring_.size();
        --queued_;
        held_ = 0;
        push(left_, sample.left);
        push(right_, sample.right);
        return;
    }
    push(left_, faded(left_.back()));
    push(right_, faded(right_.back()));
    if (++held_ > hold_frames)
        clear();
}

StereoFrame CdInput::next(Interpolation interpolation) {
    while (playing_ && position_ >= 1) {
        position_ -= 1;
        advance();
    }
    if (!playing_)
        return {};
    const StereoFrame frame{between(interpolation, left_, position_), between(interpolation, right_, position_)};
    position_ += static_cast<double>(rate_hz_) / mixer_rate_hz;
    return frame;
}
} // namespace kf
