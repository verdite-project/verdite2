// Gold picked up without a press, GAME's side (kf/platform/gold_pickup.h).
// Compiled into GAME like an original unit: it finds and takes the gold with
// the routines Interact uses (event_world_dispatch_interaction).
#include <kf/psx/libc.h>
#include <kf/platform/game_bridge.h>
#include <kf/platform/game_hooks.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/callback.h>
#include <kf/game/event_stream.h>
#include <kf/game/map_object.h>
#include <kf/game/player.h>
#include <kf/lib/math.h>

namespace gold_pickup {
bool in_use(const MapObject &object) {
    constexpr u32 template_count = sizeof(map_objects_slots.templates) / sizeof(map_objects_slots.templates[0]);
    return object.object_id != OBJECT_NONE && enum_encode<u16>(object.object_id) < template_count;
}

const MapObjectTemplate &template_of(const MapObject &object) {
    return map_objects_slots.templates[enum_encode<u16>(object.object_id)];
}

bool is_gold(const MapObject &object) {
    if (!in_use(object))
        return false;
    const MapObjectTemplate &kind = template_of(object);
    return kind.kind == MAP_OBJECT_KIND_GOLD && kind.collision_kind == MAP_OBJECT_OP_ITEM_PICKUP;
}

// Whether box keeps what is inside it from the player: a chest until it is
// opened; an item container always, since it hands its content over itself.
bool keeps_shut(const MapObject &box) {
    switch (template_of(box).collision_kind) {
    case MAP_OBJECT_OP_ANIMATED_CONTAINER:
    case MAP_OBJECT_OP_HINGED_CONTAINER:
    case MAP_OBJECT_OP_SLIDING_CONTAINER:
        return box.tail.params.linked_property.marker_id != MAP_OBJECT_MARKER_TRIGGERED;
    case MAP_OBJECT_OP_ITEM_CONTAINER:
    case MAP_OBJECT_OP_HIDDEN_ITEM_CONTAINER:
        return true;
    default:
        return false;
    }
}

// A chest disarms its gold, but only from its own first update: for a moment
// after a load the gold reads as lying free, so the boxes are asked.
bool shut_away(s32 index) {
    for (const MapObject &box : map_objects_slots.objects)
        if (in_use(box) && box.tail.params.linked_property.linked_object_index == index &&
            keeps_shut(box))
            return true;
    return false;
}

bool free_to_take(s32 index) {
    const MapObject &object = map_objects_slots.objects[index];
    return is_gold(object) && object.layer_mask != MAP_LAYER_NONE &&
           object.tail.params.gold_reward.event_mask == MAP_OBJECT_EVENT_ARMED && !shut_away(index);
}

bool player_can_take() {
    return cur_avatar_status.vitals.maximum_hp != 0 && cur_avatar_status.death_state != PLAYER_REACTION_DEATH &&
           cur_avatar_status.death_state != PLAYER_REACTION_MAP_OBJECT_FOLLOW;
}
} // namespace gold_pickup
} // namespace kf_game

using namespace kf_game;

extern "C" void kf_game_gold_pick_up(void) {
    using namespace gold_pickup;
    // event_world_dispatch_interaction's reach, facing any way.
    constexpr s32 probe_drop = 500;
    constexpr s32 reach = 800;
    constexpr s32 reach_height = 2500;
    if (!kf_hook_gold_without_press() || !player_can_take())
        return;
    VECTOR probe = cur_avatar_status.camera_position;
    probe.vy += probe_drop;
    for (s32 index = 0;; ++index) {
        index = map_object_find_interaction_target(index, &probe, reach, reach_height,
                                                   cur_avatar_status.camera_rotation_target.angles[1], ANGLE_HALF_TURN);
        if (index == -1)
            return;
        if (free_to_take(index))
            event_map_object_interact(&map_objects_slots.objects[index]);
    }
}

extern "C" int kf_game_find_gold(KfGold *piles, int capacity) {
    using namespace gold_pickup;
    int found = 0;
    for (s32 index = 0; index < MAP_OBJECT_CAPACITY && found < capacity; ++index) {
        const MapObject &object = map_objects_slots.objects[index];
        if (!is_gold(object))
            continue;
        const bool shut = shut_away(index) || object.tail.params.gold_reward.event_mask != MAP_OBJECT_EVENT_ARMED;
        piles[found++] = {static_cast<int>(index), object.tail.params.gold_reward.gold_amount, shut ? 1 : 0,
                          static_cast<int>(object.position.vx), static_cast<int>(object.position.vy),
                          static_cast<int>(object.position.vz)};
    }
    return found;
}
