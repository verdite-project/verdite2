#include <kf/platform/gyro.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kf {
namespace {
constexpr float units_per_radian = 4096.0f / (2.0f * std::numbers::pi_v<float>);

float past_rest(float rate) {
    return std::fabs(rate) < GyroAccumulator::rest_radians_per_second ? 0.0f : rate;
}
} // namespace

void GyroAccumulator::add(float pitch_rate, float yaw_rate, float seconds) {
    if (!std::isfinite(pitch_rate) || !std::isfinite(yaw_rate) || !(seconds > 0.0f))
        return;
    seconds = std::min(seconds, longest_sample_seconds);
    pending_.pitch += past_rest(pitch_rate) * seconds * units_per_radian;
    pending_.yaw += past_rest(yaw_rate) * seconds * units_per_radian;
}

void GyroAim::begin_update(GyroTurn turn, bool bow_drawn, bool invert_pitch) {
    if (!bow_drawn) {
        *this = GyroAim();
        return;
    }
    // The pad turned left turns the view left; tipped back, looks up.
    const float turn_wanted = turn.yaw + turn_carry_;
    const float pitch_wanted = (invert_pitch ? turn.pitch : -turn.pitch) + pitch_carry_;
    turn_ = static_cast<s32>(std::trunc(turn_wanted));
    pitch_ = static_cast<s32>(std::trunc(pitch_wanted));
    turn_carry_ = turn_wanted - static_cast<float>(turn_);
    pitch_carry_ = pitch_wanted - static_cast<float>(pitch_);
}

GyroTurn GyroAccumulator::take(std::uint64_t now_ns) {
    const bool stale = now_ns - last_take_ns_ > stale_ns;
    last_take_ns_ = now_ns;
    const GyroTurn turn = stale ? GyroTurn{} : pending_;
    pending_ = {};
    return turn;
}
} // namespace kf
