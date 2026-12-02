// Unit tests for the mouse in the menus (port/include/kf/platform/menu_mouse.h).
#include <kf/platform/menu_mouse.h>

#include <SDL3/SDL_mouse.h>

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

constexpr std::uint64_t ms = 1'000'000;

void buttons() {
    expect(menu_mouse_button(SDL_BUTTON_LEFT) == Action::pad_cross, "left confirms");
    expect(menu_mouse_button(SDL_BUTTON_RIGHT) == Action::pad_circle, "right backs out");
    expect(!menu_mouse_button(SDL_BUTTON_MIDDLE), "middle: nothing");
}

void a_notch_is_one_press_then_a_gap() {
    WheelSteps steps;
    expect(!steps.held(0), "still: nothing");
    steps.add(-1.0f);
    expect(steps.held(1000 * ms) == Action::pad_down, "toward the player: Down");
    expect(steps.held(1099 * ms) == Action::pad_down, "held for the press");
    expect(!steps.held(1100 * ms), "then let go");
    expect(!steps.held(2000 * ms), "one notch, one press");
}

void notches_queue_with_gaps() {
    WheelSteps steps;
    steps.add(2.0f);
    expect(steps.held(0) == Action::pad_up, "first Up");
    expect(!steps.held(100 * ms), "gap");
    expect(!steps.held(159 * ms), "still the gap");
    expect(steps.held(160 * ms) == Action::pad_up, "second Up");
    expect(!steps.held(260 * ms), "gap");
    expect(!steps.held(400 * ms), "done");
}

void fractions_add_up() {
    WheelSteps steps;
    for (int i = 0; i < 3; ++i)
        steps.add(0.3f);
    expect(!steps.held(0), "0.9 of a notch: nothing");
    steps.add(0.3f);
    expect(steps.held(0) == Action::pad_up, "past one: a step");
}

void reversing_and_the_cap() {
    WheelSteps steps;
    steps.add(3.0f);
    steps.add(-1.0f);
    expect(steps.held(0) == Action::pad_down, "a reversal drops the queued Ups");
    expect(!steps.held(100 * ms) && !steps.held(500 * ms), "and only its own notch");
    WheelSteps fast;
    fast.add(50.0f);
    int presses = 0;
    bool last = false;
    for (std::uint64_t t = 0; t < 5000 * ms; t += 10 * ms) {
        const bool now = fast.held(t).has_value();
        if (now && !last)
            ++presses;
        last = now;
    }
    expect(presses == WheelSteps::most_queued, "a flick is capped");
}
} // namespace

int main() {
    buttons();
    a_notch_is_one_press_then_a_gap();
    notches_queue_with_gaps();
    fractions_add_up();
    reversing_and_the_cap();
    if (failures == 0)
        std::printf("menu mouse: all passed\n");
    return failures == 0 ? 0 : 1;
}
