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

void full_stick_eases_to_the_dpad_rate() {
    analog_set_options({});
    const RawSticks forward{0, -1, 0, 0};
    expect(analog_velocity(AnalogAxis::forward, 0, walk, forward) == 16, "first update: one step");
    expect(analog_velocity(AnalogAxis::forward, 60, walk, forward) == 64, "then the limit");
    expect(analog_velocity(AnalogAxis::forward, -64, walk, forward) == -48, "a reversal eases");
}

void axes_follow_the_buttons_signs() {
    analog_set_options({});
    const RawSticks right_right{1, 0, 1, 0};
    expect(analog_velocity(AnalogAxis::strafe, 64, walk, right_right) == 64, "left stick right strafes right (R1)");
    expect(analog_velocity(AnalogAxis::turn, -64, walk, right_right) == -64, "right stick right turns against Left");
    const RawSticks look_up{0, 0, 0, -1};
    expect(analog_velocity(AnalogAxis::pitch, 64, walk, look_up) == 64, "right stick up looks up");
    AnalogOptions inverted;
    inverted.invert_pitch = true;
    analog_set_options(inverted);
    expect(analog_velocity(AnalogAxis::pitch, -64, walk, look_up) == -64, "inverted: up looks down");
}

void tank_mode_turns_on_the_left_stick() {
    AnalogOptions tank;
    tank.mode = StickMode::tank;
    analog_set_options(tank);
    const RawSticks left{-1, 0, 0, 0};
    expect(analog_velocity(AnalogAxis::turn, 64, walk, left) == 64, "left stick left turns left");
    expect(!analog_velocity(AnalogAxis::strafe, 0, walk, left), "strafe stays on the buttons");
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
    full_stick_eases_to_the_dpad_rate();
    axes_follow_the_buttons_signs();
    tank_mode_turns_on_the_left_stick();
    a_held_look_speeds_up();
    small_deflection_carries_its_fraction();
    disabled_reads_nothing();
    if (failures == 0)
        std::printf("analog: all passed\n");
    return failures == 0 ? 0 : 1;
}
