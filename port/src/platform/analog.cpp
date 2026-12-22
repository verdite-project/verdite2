#include <kf/platform/analog.h>

#include <verdite/stick.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace kf {
namespace {
AnalogOptions options;
std::array<verdite::StepCarry, 4> carries;
verdite::LookAcceleration look_ramp;
float look_multiplier = 1.0f;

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
    // The ramp is the right stick's; on one stick the left one turns, without it.
    case AnalogAxis::turn:
        return options.turn_sensitivity * (options.mode == StickMode::twin ? look_multiplier : 1.0f);
    case AnalogAxis::pitch: return options.pitch_sensitivity * look_multiplier;
    }
    return 1.0f;
}
} // namespace

void analog_set_options(const AnalogOptions &changed) {
    options = changed;
    for (auto &carry : carries)
        carry.reset();
    look_ramp.reset();
    look_multiplier = 1.0f;
}

void analog_look_update(RawSticks sticks, float elapsed_s) {
    if (!options.look_acceleration)
        return;
    const verdite::StickAxes held = verdite::shape_stick({sticks.right_x, sticks.right_y}, {options.look_deadzone, 1.0f});
    verdite::LookAccelerationShape shape;
    shape.max_multiplier = options.look_acceleration_max;
    shape.ramp_s = options.look_acceleration_s;
    look_multiplier = look_ramp.update(std::hypot(held.x, held.y), elapsed_s, shape);
}

const AnalogOptions &analog_options() { return options; }

void analog_forget() { carries = {}; }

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
