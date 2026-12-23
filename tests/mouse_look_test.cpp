// Unit tests for mouse look (port/include/kf/platform/mouse_look.h).
#include <kf/platform/mouse_look.h>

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

MouseLookOptions unit_rate() {
    MouseLookOptions options;
    options.turn_per_pixel = 1.0f;
    options.pitch_per_pixel = 1.0f;
    return options;
}

void still_mouse_says_nothing() {
    MouseLook look;
    look.set_options(unit_rate());
    expect(!look.velocity(AnalogAxis::turn), "no motion: the D-pad runs");
    expect(!look.velocity(AnalogAxis::forward), "never forward");
}

void motion_becomes_one_update_of_turn_then_stops_dead() {
    MouseLook look;
    look.set_options(unit_rate());
    look.add_motion(10.0f, 0.0f);
    look.add_motion(5.0f, 0.0f);
    expect(look.velocity(AnalogAxis::turn) == -15, "right turns against Left, summed");
    expect(look.velocity(AnalogAxis::turn) == 0, "the update after: stopped dead");
    expect(!look.velocity(AnalogAxis::turn), "then the D-pad again");
}

// The game pitches down by a positive velocity (R2).
void pitch_follows_the_mouse_and_inverts() {
    MouseLook look;
    look.set_options(unit_rate());
    look.add_motion(0.0f, -4.0f);
    expect(look.velocity(AnalogAxis::pitch) == -4, "mouse up looks up");
    MouseLookOptions inverted = unit_rate();
    inverted.invert_pitch = true;
    look.set_options(inverted);
    look.add_motion(0.0f, -4.0f);
    expect(look.velocity(AnalogAxis::pitch) == 4, "inverted: mouse up looks down");
}

void fractions_carry() {
    MouseLook look;
    MouseLookOptions slow = unit_rate();
    slow.turn_per_pixel = 0.25f;
    look.set_options(slow);
    s32 total = 0;
    for (int update = 0; update < 8; ++update) {
        look.add_motion(-1.0f, 0.0f);
        total += look.velocity(AnalogAxis::turn).value_or(0);
    }
    expect(total == 2, "eight quarter-units add up to two");
}

void disabled_takes_nothing() {
    MouseLook look;
    MouseLookOptions off;
    off.enabled = false;
    look.set_options(off);
    look.add_motion(100.0f, 100.0f);
    expect(!look.velocity(AnalogAxis::turn), "off: nothing");
}
} // namespace

int main() {
    still_mouse_says_nothing();
    motion_becomes_one_update_of_turn_then_stops_dead();
    pitch_follows_the_mouse_and_inverts();
    fractions_carry();
    disabled_takes_nothing();
    if (failures == 0)
        std::printf("mouse look: all passed\n");
    return failures == 0 ? 0 : 1;
}
