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

GyroTurn GyroAccumulator::take(std::uint64_t now_ns) {
    const bool stale = now_ns - last_take_ns_ > stale_ns;
    last_take_ns_ = now_ns;
    const GyroTurn turn = stale ? GyroTurn{} : pending_;
    pending_ = {};
    return turn;
}
} // namespace kf
