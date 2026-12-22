#include <kf/platform/item_turn.h>

#include <algorithm>
#include <cmath>

namespace kf {
namespace {
constexpr s32 tilt_limit = 1024; // a quarter turn: the top or the underside
constexpr s32 tilt_ease_shift = 3; // released, an eighth of the tip comes back a draw

float past_deadzone(float value, float deadzone) {
    const float magnitude = std::fabs(value);
    if (!(magnitude > deadzone) || deadzone >= 1.0f)
        return 0.0f;
    return std::copysign(std::min(1.0f, (magnitude - deadzone) / (1.0f - deadzone)), value);
}
} // namespace

PreviewTurn PreviewTurner::update(RawSticks sticks, float deadzone, GyroTurn gyro) {
    if (!options_.gyro)
        gyro = {};
    const float x = past_deadzone(sticks.right_x, deadzone);
    const float y = past_deadzone(sticks.right_y, deadzone);
    // The pad turned left brings the near side right, as the stick pushed right
    // does; tipped back, it brings the near side down.
    const s32 gyro_yaw = static_cast<s32>(std::lround(-gyro.yaw));
    const s32 gyro_tilt = static_cast<s32>(std::lround(-gyro.pitch));
    if (!options_.enabled || (x == 0.0f && y == 0.0f && gyro_yaw == 0 && gyro_tilt == 0)) {
        tilt_ -= tilt_ / (1 << tilt_ease_shift);
        return {false, 0, tilt_};
    }
    // Right brings the side nearest the eye to the right; down brings it down.
    const s32 yaw_step = static_cast<s32>(std::lround(-x * options_.turn_rate)) + gyro_yaw;
    tilt_ = std::clamp(tilt_ + static_cast<s32>(std::lround(-y * options_.turn_rate)) + gyro_tilt, -tilt_limit,
                       tilt_limit);
    return {true, yaw_step, tilt_};
}
} // namespace kf
