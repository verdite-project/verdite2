#include <kf/platform/analog.h>

#include <verdite/stick.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace kf {
namespace {
AnalogOptions options;
std::array<verdite::StepCarry, 4> carries;

// The axis's deflection, shaped, signed as the game's buttons push the axis.
float deflection(AnalogAxis axis, const RawSticks &sticks) {
    const verdite::StickShape move{options.move_deadzone, options.move_curve};
    const verdite::StickShape look{options.look_deadzone, options.look_curve};
    const float turn_sign = options.invert_turn ? 1.0f : -1.0f; // stick right turns right, against Left
    const float pitch_sign = options.invert_pitch ? 1.0f : -1.0f; // stick up looks up
    if (options.mode == StickMode::tank) {
        switch (axis) {
        case AnalogAxis::forward: return -verdite::shape_axis(sticks.left_y, move);
        case AnalogAxis::turn: return turn_sign * verdite::shape_axis(sticks.left_x, look);
        case AnalogAxis::pitch: return pitch_sign * verdite::shape_axis(sticks.right_y, look);
        case AnalogAxis::strafe: return 0.0f;
        }
        return 0.0f;
    }
    switch (axis) {
    case AnalogAxis::forward: return -verdite::shape_stick({sticks.left_x, sticks.left_y}, move).y;
    case AnalogAxis::strafe: return verdite::shape_stick({sticks.left_x, sticks.left_y}, move).x;
    case AnalogAxis::turn: return turn_sign * verdite::shape_stick({sticks.right_x, sticks.right_y}, look).x;
    case AnalogAxis::pitch: return pitch_sign * verdite::shape_stick({sticks.right_x, sticks.right_y}, look).y;
    }
    return 0.0f;
}

float sensitivity(AnalogAxis axis) {
    switch (axis) {
    case AnalogAxis::forward:
    case AnalogAxis::strafe: return options.move_sensitivity;
    case AnalogAxis::turn: return options.turn_sensitivity;
    case AnalogAxis::pitch: return options.pitch_sensitivity;
    }
    return 1.0f;
}
} // namespace

void analog_set_options(const AnalogOptions &changed) {
    options = changed;
    for (auto &carry : carries)
        carry.reset();
}

const AnalogOptions &analog_options() { return options; }

std::optional<s32> analog_velocity(AnalogAxis axis, s32 velocity, AnalogRates rates, RawSticks sticks) {
    auto &carry = carries[static_cast<std::size_t>(axis)];
    const float amount = options.enabled ? deflection(axis, sticks) : 0.0f;
    if (amount == 0.0f) {
        carry.reset();
        return std::nullopt;
    }
    const s32 most = std::max<s32>(rates.limit, 1);
    const s32 wanted = carry.take(amount * sensitivity(axis) * static_cast<float>(rates.limit), most * 4);
    // Eased by the D-pad's step, as a held button changes the velocity.
    const s32 step = std::max<s32>(rates.step, 1);
    if (velocity < wanted)
        return std::min(velocity + step, wanted);
    return std::max(velocity - step, wanted);
}
} // namespace kf
