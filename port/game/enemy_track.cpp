// GAME's half of creatures tracking the player while standing
// (kf/platform/enemy_turn.h). Compiled into GAME like an original unit.
#include <kf/psx/libc.h>
#include <kf/platform/game_hooks.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/actor.h>
#include <kf/game/player.h>
#include <kf/lib/math.h>

namespace enemy_track {
// Per actor: whether its last turn was at the player (a chase, until a turn
// elsewhere), the update it last turned in, and where it stood after the last
// update.
u8 engaged[ACTOR_CAPACITY];
u32 turned_in[ACTOR_CAPACITY];
VECTOR stood_at[ACTOR_CAPACITY];
u32 update = 1;

bool standing_engaged(s32 index) {
    const Actor &actor = actor_status.actors[index];
    if (actor.lifecycle != ACTOR_LIFECYCLE_ACTIVE || actor.health == 0 || actor.target_type == ACTOR_TARGET_DEATH)
        return false;
    if (!engaged[index] || turned_in[index] == update)
        return false;
    const VECTOR &before = stood_at[index];
    return actor.position.vx == before.vx && actor.position.vy == before.vy && actor.position.vz == before.vz;
}
} // namespace enemy_track
} // namespace kf_game

using namespace kf_game;

extern "C" void kf_game_enemy_turned(const void *actor, long at_player) {
    const s32 index = static_cast<s32>(static_cast<const Actor *>(actor) - actor_status.actors);
    if (index < 0 || index >= ACTOR_CAPACITY)
        return;
    enemy_track::engaged[index] = at_player ? 1 : 0;
    enemy_track::turned_in[index] = enemy_track::update;
}

extern "C" void kf_game_enemy_track(long speed) {
    using namespace enemy_track;
    constexpr u32 group_count = sizeof(actor_status.target_groups) / sizeof(actor_status.target_groups[0]);
    for (s32 index = 0; speed > 0 && index < ACTOR_CAPACITY; index++) {
        Actor *actor = &actor_status.actors[index];
        if (!standing_engaged(index) || actor->group_index >= group_count)
            continue;
        const s32 bearing = vector_xz_to_angle(cur_avatar_status.camera_position.vx - actor->position.vx,
                                               cur_avatar_status.camera_position.vz - actor->position.vz);
        actor_turn_toward_angle(actor, bearing, static_cast<s32>(speed),
                                actor_status.target_groups[actor->group_index].turn_acceleration);
    }
    for (s32 index = 0; index < ACTOR_CAPACITY; index++)
        stood_at[index] = actor_status.actors[index].position;
    update++;
}
