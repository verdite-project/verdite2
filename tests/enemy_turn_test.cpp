// Unit tests for the enemy turn scaling (port/include/kf/platform/enemy_turn.h).
#include <kf/platform/enemy_turn.h>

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
} // namespace

int main() {
    const TurnRates game{40, 8};
    const TurnRates same = enemy_turn_rates(game, 1.0f);
    expect(same.max_speed == 40 && same.acceleration == 8, "x1 is the game's turn");
    const TurnRates doubled = enemy_turn_rates(game, 2.0f);
    expect(doubled.max_speed == 80 && doubled.acceleration == 32, "x2: speed doubled, acceleration x4");
    const TurnRates half = enemy_turn_rates(game, 1.5f);
    expect(half.max_speed == 60 && half.acceleration == 18, "x1.5: 60 and 18");
    const TurnRates capped = enemy_turn_rates({0x300, 0x200}, 4.0f);
    expect(capped.max_speed == 0x400 && capped.acceleration == 0x400, "a step stays within a quarter turn");
    enemy_turn_set_options({1.5f, true});
    expect(enemy_track_speed() == 16, "tracking at 16 before scaling");
    enemy_turn_set_options({1.0f, true});
    expect(enemy_track_speed() == 0, "x1: no tracking");
    enemy_turn_set_options({2.0f, false});
    expect(enemy_track_speed() == 0, "tracking off");
    if (failures == 0)
        std::printf("enemy turn: all passed\n");
    return failures == 0 ? 0 : 1;
}
