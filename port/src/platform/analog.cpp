#include <kf/platform/analog.h>

#include <verdite/stick.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

namespace kf {
namespace {
AnalogOptions options;
std::array<verdite::StepCarry, 4> carries;
verdite::LookAcceleration look_ramp;
float look_multiplier = 1.0f;

std::array<bool, 4> driven; // by the stick, in the last update

bool is_look(AnalogAxis axis) { return axis == AnalogAxis::turn || axis == AnalogAxis::pitch; }

// The deflection on one stick, each axis on its own: a thumb a little off
// forward walks straight. The squared turn corrects finely.
float tank_deflection(AnalogAxis axis, const RawSticks &sticks) {
    constexpr float deadzone = 0.3f, turn_curve = 2.0f;
    if (!options.move)
        return 0.0f;
    if (axis == AnalogAxis::forward)
        return verdite::shape_axis(sticks.left_y, {deadzone, options.move_curve});
    return axis == AnalogAxis::turn ? verdite::shape_axis(sticks.left_x, {deadzone, turn_curve}) : 0.0f;
}

float twin_deflection(AnalogAxis axis, const RawSticks &sticks) {
    if (is_look(axis) ? !options.look : !options.move)
        return 0.0f;
    const verdite::StickAxes held =
        is_look(axis) ? verdite::shape_stick({sticks.right_x, sticks.right_y}, {options.look_deadzone, options.look_curve})
                      : verdite::shape_stick({sticks.left_x, sticks.left_y}, {options.move_deadzone, options.move_curve});
    return axis == AnalogAxis::strafe || axis == AnalogAxis::turn ? held.x : held.y;
}

// 1 where right or down on the stick pushes the axis as its button does.
float direction(AnalogAxis axis) {
    switch (axis) {
    case AnalogAxis::forward: return options.invert_forward ? 1.0f : -1.0f;
    case AnalogAxis::strafe: return options.invert_strafe ? -1.0f : 1.0f;
    case AnalogAxis::turn: return options.invert_turn ? 1.0f : -1.0f; // right turns right, against Left
    case AnalogAxis::pitch: return options.invert_pitch ? -1.0f : 1.0f; // down looks down, as R2 does
    }
    return 1.0f;
}

float sensitivity(AnalogAxis axis) {
    // The ramp is the right stick's; on one stick the left one turns, without it.
    const float ramp = options.mode == StickMode::twin ? look_multiplier : 1.0f;
    switch (axis) {
    case AnalogAxis::forward:
    case AnalogAxis::strafe: return options.move_sensitivity;
    case AnalogAxis::turn: return options.turn_sensitivity * ramp;
    case AnalogAxis::pitch: return options.pitch_sensitivity * ramp;
    }
    return 1.0f;
}

bool eases(AnalogAxis axis) { return is_look(axis) && (options.mode == StickMode::tank || options.look_ease); }

bool stops_dead(AnalogAxis axis) {
    return is_look(axis) && options.mode == StickMode::twin && (!options.look_ease || options.look_stops);
}

// The most an update may ask for: a walk no faster than the game's, whose
// animation it has; a look past it, with a bound on a wild sensitivity.
s32 most(AnalogAxis axis, s32 limit) { return std::max<s32>(limit, 1) * (is_look(axis) ? 4 : 1); }
} // namespace

void analog_set_options(const AnalogOptions &changed) {
    options = changed;
    for (auto &carry : carries)
        carry.reset();
    driven = {};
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

bool analog_has_left_stick() { return options.enabled && options.move; }

void analog_forget() {
    carries = {};
    driven = {};
}

std::optional<s32> analog_velocity(AnalogAxis axis, s32 velocity, AnalogRates rates, RawSticks sticks) {
    const auto index = static_cast<std::size_t>(axis);
    auto &carry = carries[index];
    float amount = 0.0f;
    if (options.enabled)
        amount = options.mode == StickMode::tank ? tank_deflection(axis, sticks) : twin_deflection(axis, sticks);
    const bool was_driven = std::exchange(driven[index], amount != 0.0f);
    if (amount == 0.0f) {
        carry.reset();
        return was_driven && stops_dead(axis) ? std::optional<s32>(0) : std::nullopt;
    }
    const float asked = amount * direction(axis) * sensitivity(axis) * static_cast<float>(rates.limit);
    const s32 wanted = carry.take(asked, most(axis, rates.limit));
    if (!eases(axis))
        return wanted;
    const s32 step = std::max<s32>(rates.step, 1);
    return std::clamp(wanted, velocity - step, velocity + step);
}
} // namespace kf
