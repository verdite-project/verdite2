// Unit tests for the analog sticks' velocities (port/include/kf/platform/analog.h).
#include <kf/platform/analog.h>

#include <cstdio>

using namespace kf;

namespace {
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

constexpr AnalogRates walk{64, 16};
constexpr RawSticks centred{};

void centred_stick_leaves_the_dpad() {
    analog_set_options({});
    expect(!analog_velocity(AnalogAxis::forward, 12, walk, centred), "centred: no velocity");
    expect(!analog_velocity(AnalogAxis::turn, 12, walk, {0, 0, 0.1f, 0}), "inside the deadzone: no velocity");
}

void the_stick_is_direct() {
    analog_set_options({});
    const RawSticks forward{0, -1, 0, 0}, right{0, 0, 1, 0};
    expect(analog_velocity(AnalogAxis::forward, 0, walk, forward) == 64, "the walk's full speed at once");
    expect(analog_velocity(AnalogAxis::turn, 0, walk, right) == -64, "and the turn's");
    expect(!analog_velocity(AnalogAxis::forward, 64, walk, centred), "a released walk is the game's to decay");
    expect(analog_velocity(AnalogAxis::turn, -64, walk, centred) == 0, "a released turn stops dead");
    expect(!analog_velocity(AnalogAxis::turn, 0, walk, centred), "once, and then it is the D-pad's");
    AnalogOptions fast;
    fast.move_sensitivity = 1.5f;
    fast.turn_sensitivity = 1.5f;
    analog_set_options(fast);
    expect(analog_velocity(AnalogAxis::forward, 0, walk, forward) == 64, "no walk past the game's own");
    expect(analog_velocity(AnalogAxis::turn, 0, walk, right) == -96, "a turn may be");
}

void an_eased_look_is_the_dpads() {
    AnalogOptions eased;
    eased.look_ease = true;
    analog_set_options(eased);
    const RawSticks right{0, 0, 1, 0};
    expect(analog_velocity(AnalogAxis::turn, 0, walk, right) == -16, "first update: one step");
    expect(analog_velocity(AnalogAxis::turn, -60, walk, right) == -64, "then the limit");
    expect(analog_velocity(AnalogAxis::turn, 64, walk, right) == 48, "a reversal eases");
    expect(!analog_velocity(AnalogAxis::turn, -64, walk, centred), "released, the game's own decay");
    expect(analog_velocity(AnalogAxis::forward, 0, walk, {0, -1, 0, 0}) == 64, "the walk stays direct");
    eased.look_stops = true;
    analog_set_options(eased);
    expect(analog_velocity(AnalogAxis::turn, 0, walk, right) == -16, "still eased in");
    expect(analog_velocity(AnalogAxis::turn, -16, walk, centred) == 0, "but stopping dead");
}

void each_stick_can_be_given_back() {
    AnalogOptions walk_only;
    walk_only.look = false;
    analog_set_options(walk_only);
    expect(!analog_velocity(AnalogAxis::turn, 0, walk, {0, -1, 1, 0}), "no look");
    expect(analog_velocity(AnalogAxis::forward, 0, walk, {0, -1, 1, 0}) == 64 && analog_has_left_stick(), "a walk");
    AnalogOptions look_only;
    look_only.move = false;
    analog_set_options(look_only);
    expect(!analog_velocity(AnalogAxis::forward, 0, walk, {0, -1, 1, 0}) && !analog_has_left_stick(), "no walk");
    expect(analog_velocity(AnalogAxis::turn, 0, walk, {0, -1, 1, 0}) == -64, "a look");
}

void axes_follow_the_buttons_signs() {
    analog_set_options({});
    const RawSticks right_right{1, 0, 1, 0};
    expect(analog_velocity(AnalogAxis::strafe, 64, walk, right_right) == 64, "left stick right strafes right (R1)");
    expect(analog_velocity(AnalogAxis::turn, -64, walk, right_right) == -64, "right stick right turns against Left");
    const RawSticks look_up{0, 0, 0, -1};
    expect(analog_velocity(AnalogAxis::pitch, -64, walk, look_up) == -64, "right stick up looks up (L2, the game's minus)");
    AnalogOptions inverted;
    inverted.invert_pitch = true;
    analog_set_options(inverted);
    expect(analog_velocity(AnalogAxis::pitch, 64, walk, look_up) == 64, "inverted: up looks down");
    AnalogOptions backwards;
    backwards.invert_forward = backwards.invert_strafe = true;
    analog_set_options(backwards);
    expect(analog_velocity(AnalogAxis::forward, 0, walk, {0, -1, 0, 0}) == -64, "inverted: up walks back");
    expect(analog_velocity(AnalogAxis::strafe, 0, walk, right_right) == -64, "inverted: right steps left");
}

void tank_mode_turns_on_the_left_stick() {
    AnalogOptions tank;
    tank.mode = StickMode::tank;
    analog_set_options(tank);
    const RawSticks left{-1, 0, 0, 0};
    expect(analog_velocity(AnalogAxis::turn, 64, walk, left) == 64, "left stick left turns left");
    expect(!analog_velocity(AnalogAxis::strafe, 0, walk, left), "strafe stays on the buttons");
    expect(analog_velocity(AnalogAxis::turn, 0, walk, left) == 16, "eased as the D-pad");
    expect(!analog_velocity(AnalogAxis::turn, 64, walk, centred), "and decaying as it does");
    expect(!analog_velocity(AnalogAxis::pitch, 0, walk, {0, 0, 0, -1}), "the right stick is not read");
    expect(!analog_velocity(AnalogAxis::turn, 0, walk, {-0.25f, -1, 0, 0}), "a little off forward walks straight");
    expect(analog_velocity(AnalogAxis::turn, 16, walk, {-0.66f, 0, 0, 0}) == 16, "half a push is a quarter turn");
}

void a_held_look_speeds_up() {
    AnalogOptions ramped;
    ramped.look_acceleration = true;
    analog_set_options(ramped);
    const RawSticks right{0, 0, 1, 0};
    analog_look_update(right, 0.0f);
    expect(analog_velocity(AnalogAxis::turn, -64, walk, right) == -64, "at first the stick's own rate");
    for (int update = 0; update < 10; ++update)
        analog_look_update(right, 0.05f);
    expect(analog_velocity(AnalogAxis::turn, -140, walk, right) == -140, "held half a second: 2.2 times it");
    expect(analog_velocity(AnalogAxis::forward, 64, walk, {0, -1, 1, 0}) == 64, "the walk is not sped up");
    analog_set_options({});
    for (int update = 0; update < 10; ++update)
        analog_look_update(right, 0.05f);
    expect(analog_velocity(AnalogAxis::turn, -64, walk, right) == -64, "off by default");
}

void small_deflection_carries_its_fraction() {
    AnalogOptions linear;
    linear.move_deadzone = 0.0f;
    analog_set_options(linear);
    const AnalogRates slow{3, 3};
    const RawSticks third{0, -1.0f / 3.0f, 0, 0};
    s32 total = 0;
    for (int update = 0; update < 30; ++update)
        total += *analog_velocity(AnalogAxis::forward, 0, slow, third);
    expect(total >= 29 && total <= 30, "a third of 3 a update adds up to about 1 a update");
}

void disabled_reads_nothing() {
    AnalogOptions off;
    off.enabled = false;
    analog_set_options(off);
    expect(!analog_velocity(AnalogAxis::forward, 0, walk, {0, -1, 0, 0}), "off: the D-pad runs");
}
} // namespace

int main() {
    centred_stick_leaves_the_dpad();
    the_stick_is_direct();
    an_eased_look_is_the_dpads();
    each_stick_can_be_given_back();
    axes_follow_the_buttons_signs();
    tank_mode_turns_on_the_left_stick();
    a_held_look_speeds_up();
    small_deflection_carries_its_fraction();
    disabled_reads_nothing();
    if (failures == 0)
        std::printf("analog: all passed\n");
    return failures == 0 ? 0 : 1;
}
