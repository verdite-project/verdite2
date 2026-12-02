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

PreviewTurn PreviewTurner::update(RawSticks sticks, float deadzone) {
    const float x = past_deadzone(sticks.right_x, deadzone);
    const float y = past_deadzone(sticks.right_y, deadzone);
    if (!options_.enabled || (x == 0.0f && y == 0.0f)) {
        tilt_ -= tilt_ / (1 << tilt_ease_shift);
        return {false, 0, tilt_};
    }
    // Right brings the side nearest the eye to the right; down brings it down.
    const s32 yaw_step = static_cast<s32>(std::lround(-x * options_.turn_rate));
    tilt_ = std::clamp(tilt_ + static_cast<s32>(std::lround(-y * options_.turn_rate)), -tilt_limit, tilt_limit);
    return {true, yaw_step, tilt_};
}
} // namespace kf
