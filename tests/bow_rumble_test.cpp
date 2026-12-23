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
constexpr RumbleWave nothing{0, 0, 0, 0};

// One world update's bow, and what the pad plays at that moment; nothing when still.
RumbleWave after(BowRumble &rumble, BowState bow, std::uint64_t now_ns) {
    rumble.update(bow, now_ns);
    return rumble.wave(now_ns).value_or(nothing);
}

void a_full_draw_and_loose() {
    BowRumble rumble;
    expect(after(rumble, {true, false, -1}, 0) == nothing, "held, idle: still");
    const RumbleWave click = after(rumble, {true, false, 0}, 100 * ms);
    expect(click.high > 0.5f && click.high > click.low, "nocked: a click");
    const RumbleWave early = after(rumble, {true, false, 600}, 200 * ms);
    const RumbleWave late = after(rumble, {true, false, 3000}, 300 * ms);
    expect(early.high > 0 && late.high > early.high, "the creak strengthens with the tension");
    expect(late.low_hz > early.low_hz && late.high_hz > early.high_hz, "and rises in pitch");
    const RumbleWave strain = after(rumble, {true, false, BowRumble::full_draw}, 400 * ms);
    expect(strain.low >= 0.22f && strain.low <= 0.38f && strain.low_hz == 150, "full draw: the strain");
    const RumbleWave twang = after(rumble, {true, true, 0}, 500 * ms);
    expect(twang.low > 0.74f && twang.high > 0.94f, "loosed at full draw: a full twang");
    const RumbleWave dying = after(rumble, {true, true, 800}, 600 * ms);
    expect(dying.low > 0 && dying.low < twang.low / 4, "dying away");
    expect(after(rumble, {true, true, 1600}, 700 * ms) == nothing, "gone in a fifth of a second");
    expect(after(rumble, {true, false, -1}, 800 * ms) == nothing, "idle again: still");
}

void a_weak_loose_is_weaker() {
    BowRumble rumble;
    rumble.update({true, false, 0}, 0);
    rumble.update({true, false, 1000}, 100 * ms);
    const RumbleWave twang = after(rumble, {true, true, 0}, 200 * ms);
    expect(twang.low > 0.3f && twang.low < 0.45f, "a quarter draw: about half a twang");
}

void a_stopped_world_is_still() {
    BowRumble rumble;
    rumble.update({true, false, 0}, 0);
    rumble.update({true, false, 2000}, 100 * ms);
    expect(rumble.wave(200 * ms).has_value(), "between updates: still drawn");
    expect(!rumble.wave(300 * ms).has_value(), "a menu open: still");
}

void other_weapons_and_off() {
    BowRumble rumble;
    expect(after(rumble, {false, false, 500}, 0) == nothing && after(rumble, {false, false, 900}, 0) == nothing,
           "a sword's swing: nothing");
    BowRumble off(BowRumbleOptions{false});
    expect(after(off, {true, false, 0}, 0) == nothing, "off: nothing");
}
} // namespace

int main() {
    a_full_draw_and_loose();
    a_weak_loose_is_weaker();
    a_stopped_world_is_still();
    other_weapons_and_off();
    if (failures == 0)
        std::printf("bow rumble: all passed\n");
    return failures == 0 ? 0 : 1;
}
