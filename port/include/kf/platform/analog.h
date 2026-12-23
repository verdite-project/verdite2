#ifndef KF_PLATFORM_ANALOG_H
#define KF_PLATFORM_ANALOG_H

// Analog movement and look from the gamepad's sticks. GAME's player update asks
// for each velocity it steers (kf_hook_player_axis); while the stick is centred
// the answer is empty and the game's own D-pad branches run. The velocity is the
// stick's at once; a released walk decays as a released button's, and a released
// look stops. main's Analog.

#include <kf/platform/types.h>

#include <optional>

namespace kf {
// Twin stick: the left stick walks and strafes, the right turns and looks.
// Tank (one stick): the left walks and turns, eased as the D-pad is; the right is
// not read, and L1, R1, L2 and R2 still strafe and look.
enum class StickMode : u8 { twin, tank };

struct AnalogOptions {
    bool enabled = true;
    StickMode mode = StickMode::twin;
    bool look = true; // the right stick turns and looks
    bool move = true; // the left walks; off, it is the D-pad again
    float turn_sensitivity = 1.0f; // 1: full deflection is the D-pad's rate
    float pitch_sensitivity = 1.0f;
    float move_sensitivity = 1.0f;
    float look_deadzone = 0.15f; // these and the look curve are twin stick's
    float move_deadzone = 0.15f;
    float look_curve = 1.35f;
    float move_curve = 1.0f;
    bool invert_turn = false;
    bool invert_pitch = false;
    bool invert_strafe = false;
    bool invert_forward = false;
    // Twin stick's look as a held D-pad: a few updates to full speed and to rest.
    bool look_ease = false;
    bool look_stops = false; // with the ease, but stopping dead when let go
    // "2D with acceleration": the look speeds up while the right stick is held out.
    bool look_acceleration = false;
    float look_acceleration_max = 2.2f; // times the stick's own speed, reached after
    float look_acceleration_s = 0.5f;
};
void analog_set_options(const AnalogOptions &options);

// The velocities the player update steers, signed as its buttons push them:
// forward is Up, strafe is R1 (right), turn is Left, pitch is R2 (looks up).
enum class AnalogAxis : u8 { forward, strafe, turn, pitch };

// The D-pad's rates on an axis this update, in the game's units: the most it
// reaches and how much it changes in one update.
struct AnalogRates {
    s32 limit;
    s32 step;
};

// The sticks, -1..1, right and down positive.
struct RawSticks {
    float left_x, left_y, right_x, right_y;
};

// The axis's new velocity from these sticks: full deflection is limit times
// the sensitivity (whole units, the fraction carried to the next update), or on
// its way there from velocity by the D-pad's step where the options ease it.
// Empty while the stick is centred, after one 0 where it stops dead.
// Asked once per axis per game update. No host calls, so it tests on its own.
std::optional<s32> analog_velocity(AnalogAxis axis, s32 velocity, AnalogRates rates, RawSticks sticks);
// Once per game update, before its axes: the look acceleration's ramp, over the
// time since the last update.
void analog_look_update(RawSticks sticks, float elapsed_s);
const AnalogOptions &analog_options();
// While the player is steered, whether the left stick walks and so is not the D-pad.
bool analog_has_left_stick();
// Drops the fractions carried from the update before: a save state was loaded.
void analog_forget();
}

#endif // KF_PLATFORM_ANALOG_H
