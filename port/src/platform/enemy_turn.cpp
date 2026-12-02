#include <kf/platform/enemy_turn.h>
#include <kf/platform/game_hooks.h>

#include <algorithm>
#include <cmath>

namespace kf {
namespace {
constexpr s32 max_step = 0x400; // a quarter turn
EnemyTurnOptions options;
} // namespace

void enemy_turn_set_options(const EnemyTurnOptions &changed) {
    options = changed;
    options.multiplier = std::clamp(options.multiplier, 1.0f, 4.0f);
}

s32 enemy_track_speed() {
    constexpr s32 track_speed = 16;
    return options.track && options.multiplier > 1.0f ? track_speed : 0;
}

TurnRates enemy_turn_rates(TurnRates rates, float multiplier) {
    if (!(multiplier > 1.0f))
        return rates;
    const auto scaled = [](s32 value, float factor) {
        return static_cast<s32>(std::clamp(std::lround(value * factor), long(-max_step), long(max_step)));
    };
    return {scaled(rates.max_speed, multiplier), scaled(rates.acceleration, multiplier * multiplier)};
}
} // namespace kf

// Game thread: actor_turn_toward_angle, for a turn at the player.
extern "C" long kf_hook_enemy_turn_speed(long max_speed) {
    return kf::enemy_turn_rates({static_cast<kf::s32>(max_speed), 0}, kf::options.multiplier).max_speed;
}

extern "C" long kf_hook_enemy_turn_acceleration(long acceleration) {
    return kf::enemy_turn_rates({0, static_cast<kf::s32>(acceleration)}, kf::options.multiplier).acceleration;
}
