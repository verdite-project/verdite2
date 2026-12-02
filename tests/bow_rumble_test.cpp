// Unit tests for the bow's rumble (port/include/kf/platform/bow_rumble.h).
#include <kf/platform/bow_rumble.h>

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

void a_full_draw_and_loose() {
    BowRumble rumble;
    expect(rumble.update({true, false, -1}, 0).high == 0, "held, idle: still");
    const Rumble click = rumble.update({true, false, 0}, 100 * ms);
    expect(click.high > 0 && click.low == 0, "nocked: a click");
    const Rumble early = rumble.update({true, false, 600}, 200 * ms);
    const Rumble late = rumble.update({true, false, 3000}, 300 * ms);
    expect(early.high > 0 && late.high > early.high, "the creak rises with the tension");
    const Rumble strain = rumble.update({true, false, BowRumble::full_draw}, 400 * ms);
    expect(strain.low > late.low, "full draw: the strain");
    const Rumble twang = rumble.update({true, true, 0}, 500 * ms);
    expect(twang.low > 60000, "loosed at full draw: a full twang");
    const Rumble dying = rumble.update({true, true, 800}, 600 * ms);
    expect(dying.low > 0 && dying.low < twang.low, "dying away");
    expect(rumble.update({true, true, 1600}, 700 * ms).low == 0, "gone in a fifth of a second");
    expect(rumble.update({true, false, -1}, 800 * ms).low == 0, "idle again: still");
}

void a_weak_loose_is_weak() {
    BowRumble rumble;
    rumble.update({true, false, 0}, 0);
    rumble.update({true, false, 1000}, 100 * ms);
    const Rumble twang = rumble.update({true, true, 0}, 200 * ms);
    expect(twang.low > 0 && twang.low < 20000, "a quarter draw: a quarter twang");
}

void other_weapons_and_off() {
    BowRumble rumble;
    expect(rumble.update({false, false, 500}, 0).low == 0 && rumble.update({false, false, 900}, 0).high == 0,
           "a sword's swing: nothing");
    BowRumble off(BowRumbleOptions{false});
    expect(off.update({true, false, 0}, 0).high == 0, "off: nothing");
}
} // namespace

int main() {
    a_full_draw_and_loose();
    a_weak_loose_is_weak();
    other_weapons_and_off();
    if (failures == 0)
        std::printf("bow rumble: all passed\n");
    return failures == 0 ? 0 : 1;
}
