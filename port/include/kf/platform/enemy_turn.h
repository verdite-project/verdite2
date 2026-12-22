#ifndef KF_PLATFORM_ENEMY_TURN_H
#define KF_PLATFORM_ENEMY_TURN_H

// Enemies turn faster at the player: a player who turns with a mouse should
// not be circling something that turns at a pad's pace. Every creature turn
// goes through GAME's actor_turn_toward_angle; a turn whose target is the
// player's bearing (a chase) has its top speed scaled by the multiplier and its
// acceleration by the square, so any turn takes 1/k the time. Wandering turns
// keep the game's pace. Verdite2's EnemyTurn, on the decomp.

#include <kf/platform/types.h>

namespace kf {
struct EnemyTurnOptions {
    float multiplier = 1.0f; // 1 is the game's own turn; 1 to 8
    // A creature that has chased the player keeps turning at them while it
    // stands, between updates (gameplay.enemy_track). Inert at x1.
    bool track = true;
};
// The top speed a standing creature tracks at, before the multiplier's
// scaling: between the slowest chase Verdite2 measured (11) and the player's
// walking turn (0x1C). 0 when tracking is off or the multiplier is x1.
s32 enemy_track_speed();
void enemy_turn_set_options(const EnemyTurnOptions &options);

// A turn's top speed and acceleration, in angle units (4096 a turn) an update.
struct TurnRates {
    s32 max_speed;
    s32 acceleration;
};
// Scaled by the multiplier; a step stays under a quarter turn, so the game's
// overshoot test (half a turn either side of the target) still sees the target.
TurnRates enemy_turn_rates(TurnRates rates, float multiplier);
}

#endif // KF_PLATFORM_ENEMY_TURN_H
