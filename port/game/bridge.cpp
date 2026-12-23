// GAME's half of the port's bridge (kf/platform/game_bridge.h). Compiled into
// GAME like an original unit (same namespace and sections), so it reads the
// game's state and calls its functions directly.
#include <kf/psx/libc.h>
#include <kf/platform/game_bridge.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/actor.h>
#include <kf/game/audio.h>
#include <kf/game/callback.h>
#include <kf/game/card.h>
#include <kf/game/cd.h>
#include <kf/game/event_counter.h>
#include <kf/game/item.h>
#include <kf/game/effect.h>
#include <kf/game/map_cell.h>
#include <kf/game/map_object.h>
#include <kf/game/map_placed.h>
#include <kf/game/menu.h>
#include <kf/game/event_state.h>
#include <kf/game/event_stream.h>
#include <kf/game/graphics.h>
#include <kf/game/notify.h>
#include <kf/game/notify_types.h>
#include <kf/game/player.h>
#include <kf/game/resources.h>

namespace bridge {
// The new-game spawn: a place inside the 80x80 tile map. The reload snaps to
// the floor at the player's position and indexes the tile map there unclamped.
constexpr s32 park_x = 0x00011800;
constexpr s32 park_y = -0x3200;
constexpr s32 park_z = 0x00018000;

bool in_tile_map(s32 x, s32 z) {
    const u32 tile_x = static_cast<u32>(x >> MAP_CELL_POSITION_SHIFT);
    const u32 tile_z = static_cast<u32>(z >> MAP_CELL_POSITION_SHIFT);
    return tile_x < MAP_WORLD_GRID_SIDE && tile_z < MAP_WORLD_GRID_SIDE;
}

// The centre of the region's map objects; false when the region placed none.
bool map_objects_centre(VECTOR *centre) {
    long long sum_x = 0, sum_y = 0, sum_z = 0;
    long long count = 0;
    for (const MapObject &object : map_objects_slots.objects) {
        if (object.action == MAP_OBJECT_OP_NONE)
            continue;
        sum_x += object.position.vx;
        sum_y += object.position.vy;
        sum_z += object.position.vz;
        ++count;
    }
    if (count == 0)
        return false;
    centre->vx = static_cast<s32>(sum_x / count);
    centre->vy = static_cast<s32>(sum_y / count);
    centre->vz = static_cast<s32>(sum_z / count);
    return true;
}
struct Landing {
    s32 x, y, z;
    u16 layer_index;
};

// A cell's floor on one layer: the height the game's own probe finds at the
// cell's centre, when it is exactly the cell's elevation (no wall, step or pit).
bool floor_height(s32 cell_x, s32 cell_z, u16 layer_index, s32 *height) {
    if (cell_x < 0 || cell_z < 0 || cell_x >= MAP_WORLD_GRID_SIDE || cell_z >= MAP_WORLD_GRID_SIDE)
        return false;
    const MapOccupancyLayer &layer = pl_ext_7540.map_cells[cell_z][cell_x].layer[layer_index];
    if (layer.object_index == MAP_CELL_NO_OBJECT_INDEX)
        return false;
    const s32 x = (cell_x << MAP_CELL_POSITION_SHIFT) + MAP_CELL_SIZE / 2;
    const s32 z = (cell_z << MAP_CELL_POSITION_SHIFT) + MAP_CELL_SIZE / 2;
    const s32 expected = -static_cast<s32>(layer.elevation) * (1 << MAP_CELL_ELEVATION_SHIFT);
    const MapLayerMask mask = layer_index == 0 ? MAP_LAYER_FIRST : MAP_LAYER_SECOND;
    if (collision_sample_map_layer_height(mask, x, z, PLAYER_COLLISION_RADIUS, PLAYER_HEIGHT) != expected)
        return false;
    *height = expected;
    return true;
}

// Open floor: the cell and its four neighbours are floor at one height.
bool open_floor(s32 cell_x, s32 cell_z, u16 layer_index, s32 *height) {
    if (!floor_height(cell_x, cell_z, layer_index, height))
        return false;
    constexpr s32 steps[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (const auto &step : steps) {
        s32 neighbour;
        if (!floor_height(cell_x + step[0], cell_z + step[1], layer_index, &neighbour) || neighbour != *height)
            return false;
    }
    return true;
}

// The open floor cell nearest to near, on either layer.
bool nearest_open_floor(const VECTOR &near, Landing *landing) {
    const s32 near_x = near.vx >> MAP_CELL_POSITION_SHIFT;
    const s32 near_z = near.vz >> MAP_CELL_POSITION_SHIFT;
    int best = -1;
    for (s32 cell_z = 0; cell_z < MAP_WORLD_GRID_SIDE; ++cell_z)
        for (s32 cell_x = 0; cell_x < MAP_WORLD_GRID_SIDE; ++cell_x) {
            const int distance = int(cell_x - near_x) * (cell_x - near_x) + int(cell_z - near_z) * (cell_z - near_z);
            if (best >= 0 && distance >= best)
                continue;
            for (u16 layer_index = 0; layer_index < 2; ++layer_index) {
                s32 height;
                if (!open_floor(cell_x, cell_z, layer_index, &height))
                    continue;
                best = distance;
                *landing = {(cell_x << MAP_CELL_POSITION_SHIFT) + MAP_CELL_SIZE / 2, height,
                            (cell_z << MAP_CELL_POSITION_SHIFT) + MAP_CELL_SIZE / 2, layer_index};
                break;
            }
        }
    return best >= 0;
}
} // namespace bridge
} // namespace kf_game

using namespace kf_game;

extern "C" KfGamePlayer kf_game_player(void) {
    KfGamePlayer player{};
    const PlayerVitals &vitals = cur_avatar_status.vitals;
    // GAME clears the player until an area is up, so the maximum HP says whether there is one.
    player.in_area = vitals.maximum_hp != 0;
    player.region = asset_status.current_map_region_id;
    player.x = cur_avatar_status.camera_position.vx;
    player.y = cur_avatar_status.camera_position.vy;
    player.z = cur_avatar_status.camera_position.vz;
    player.hp = vitals.current_hp;
    player.max_hp = vitals.maximum_hp;
    player.mp = vitals.current_mp;
    player.max_mp = vitals.maximum_mp;
    player.yaw = cur_avatar_status.camera_rotation_target.angles[1];
    player.pitch = cur_avatar_status.camera_rotation_target.angles[0];
    return player;
}

extern "C" const char *kf_game_warp(int region) {
    if (cur_avatar_status.vitals.maximum_hp == 0)
        return "no area is loaded";
    if (region < 0 || region >= KF_GAME_REGION_COUNT)
        return "no such region (0 to 7)";
    VECTOR &position = cur_avatar_status.camera_position;
    if (!bridge::in_tile_map(position.vx, position.vz)) {
        position.vx = bridge::park_x;
        position.vy = bridge::park_y;
        position.vz = bridge::park_z;
    }
    const int from = asset_status.current_map_region_id;
    // As the reload after death does: effects may draw models the new region
    // does not load.
    for (EffectRecord &effect : effect_status.records)
        effect.type = EFFECT_SLOT_FREE;
    // The menu's load path: region data, models, textures, sounds and score.
    player_reload_map_resources(region, region, region, region, region, RESOURCE_REQUEST_KEEP);
    if (from == region)
        return nullptr;
    // The reload kept the previous region's position, where the new region may
    // have no floor; stand on open floor near the new region's objects instead.
    VECTOR centre = position;
    bridge::map_objects_centre(&centre);
    bridge::Landing landing;
    if (!bridge::nearest_open_floor(centre, &landing))
        return "the region has no open floor to stand on";
    position.vx = landing.x;
    position.vy = landing.y;
    position.vz = landing.z;
    cur_avatar_status.map_layer_index = landing.layer_index;
    player_sync_position_to_map();
    return nullptr;
}

extern "C" const char *kf_game_open_save_menu(void) {
    if (cur_avatar_status.vitals.maximum_hp == 0)
        return "no area is loaded";
    // The save point's use (event_world_dispatch_interaction, MAP_OBJECT_OP_SAVE_POINT).
    event_world_state_save_slot(asset_status.active_resource_ids[RESOURCE_SLOT_MAP_REGION]);
    player_render_frame_and_release_pool();
    menu_card_save_browser();
    return nullptr;
}

extern "C" const char *kf_game_open_shop(int kind) {
    constexpr s32 shop_kinds = sizeof(menu_item_mask_pages) / sizeof(menu_item_mask_pages[0]);
    if (cur_avatar_status.vitals.maximum_hp == 0)
        return "no area is loaded";
    if (kind < 0 || kind >= shop_kinds)
        return "no such shop";
    // As event_target_stream's end does for a keeper.
    player_render_frame_and_release_pool();
    menu_item_buy_sell_controller(kind);
    return nullptr;
}

extern "C" const char *kf_game_show_message(int archive, int entry) {
    constexpr s32 item_entries = 548, talk_entries = 755; // the disc's
    if (cur_avatar_status.vitals.maximum_hp == 0)
        return "no area is loaded";
    const bool in_talk = archive == RESOURCE_ARCHIVE_TALK && entry < talk_entries;
    const bool in_item = archive == RESOURCE_ARCHIVE_ITEM && entry < item_entries;
    if (!in_talk && !in_item)
        return "no such message";
    if (cd_archive_entry_extent(static_cast<u16>(archive), static_cast<u16>(entry), NULL) == 0)
        return "that message is empty";
    menu_show_transition_image(static_cast<u16>(archive), static_cast<u16>(entry));
    return nullptr;
}

extern "C" const char *kf_game_show_notice(int id, int amount) {
    if (cur_avatar_status.vitals.maximum_hp == 0)
        return "no area is loaded";
    notify_enqueue(enum_decode<NotificationId>(static_cast<u8>(id)), static_cast<s32>(amount));
    return nullptr;
}

extern "C" const char *kf_game_open_map(void) {
    // The ITEM page's three maps (menu_item_selection_controller: 67, 68, 69).
    constexpr s32 first_map_item = 67;
    constexpr s32 map_item_count = 3;
    if (cur_avatar_status.vitals.maximum_hp == 0)
        return "no area is loaded";
    if (cur_avatar_status.death_state == PLAYER_REACTION_DEATH)
        return "the player is dead";
    for (s32 item = first_map_item; item < first_map_item + map_item_count; ++item) {
        if (event_item_counters_table[item] == 0)
            continue;
        // The root menu's enter and leave around the ITEM page's own calls.
        menu_enter_display_state(1);
        menu_release_item_model();
        menu_show_map_preview(item);
        menu_play_sound_cue(MENU_SOUND_CANCEL);
        menu_exit_display_state(FALSE);
        return nullptr;
    }
    return "no map is held";
}

extern "C" const char *kf_game_set_item_count(int item, int count) {
    if (item < 0 || item >= ITEM_ID_COUNT)
        return "no such item";
    if (count < 0 || count > 255)
        return "count must be 0..255";
    event_item_counters_table[item] = static_cast<u8>(count);
    return nullptr;
}

extern "C" int kf_game_find_talkers(KfTalker *talkers, int capacity) {
    constexpr u8 free_slot = 0xFF;
    constexpr u32 group_count = sizeof(actor_status.target_groups) / sizeof(actor_status.target_groups[0]);
    int found = 0;
    for (int index = 0; index < ACTOR_CAPACITY && found < capacity; ++index) {
        const Actor &actor = actor_status.actors[index];
        if (enum_encode<u8>(actor.slot_state) == free_slot || actor.group_index >= group_count)
            continue;
        const TargetCandidate *script = actor_status.target_groups[actor.group_index].targets[0].pointer;
        if (script == NULL || script->type != ACTOR_TARGET_EVENT_STREAM)
            continue;
        talkers[found++] = {index, static_cast<int>(actor.position.vx), static_cast<int>(actor.position.vy),
                            static_cast<int>(actor.position.vz)};
    }
    return found;
}

extern "C" KfBow kf_game_bow(void) {
    const ObjectId weapon = cur_avatar_status.equipped_weapon_id;
    return {weapon == ITEM_BOW || weapon == ITEM_ARBALEST,
            cur_avatar_status.weapon_attack_mode == ANIMATION_CLIP_SECOND, cur_avatar_status.weapon_attack_phase};
}

extern "C" int kf_game_bow_drawn(void) {
    const ObjectId weapon = cur_avatar_status.equipped_weapon_id;
    return (weapon == ITEM_BOW || weapon == ITEM_ARBALEST) && cur_avatar_status.weapon_attack_phase >= 0 &&
           cur_avatar_status.weapon_attack_mode == ANIMATION_CLIP_FIRST;
}

extern "C" const char *kf_game_equip_weapon(int weapon_id) {
    if (weapon_id < 0 || weapon_id > enum_value(ITEM_ARBALEST))
        return "not a weapon id";
    if (event_item_counters_table[weapon_id] == 0)
        return "the player does not hold it";
    player_equip_weapon(static_cast<ObjectId>(weapon_id));
    return nullptr;
}

extern "C" const char *kf_game_ready_spell(int spell) {
    if (spell < 0 || spell > enum_value(EFFECT_KIND_HEAL_AND_CURE))
        return "not a spell the player can cast";
    if (cur_avatar_status.vitals.maximum_hp == 0)
        return "no area is loaded";
    constexpr u16 enough_magic = 999;
    cur_avatar_status.primary_magic_shortcut_id = static_cast<decltype(cur_avatar_status.primary_magic_shortcut_id)>(spell);
    cur_avatar_status.vitals.maximum_mp = cur_avatar_status.vitals.current_mp = enough_magic;
    cur_avatar_status.magic_charge = PLAYER_CHARGE_FULL;
    return nullptr;
}

// The interaction asks the object's template (event_world_dispatch_interaction).
static int find_objects(MapObjectOperation kind, KfTalker *found_objects, int capacity) {
    int found = 0;
    int index = 0;
    for (const MapObject &object : map_objects_slots.objects) {
        if (found < capacity && object.object_id != OBJECT_NONE &&
            map_objects_slots.templates[enum_encode<u16>(object.object_id)].collision_kind == kind)
            found_objects[found++] = {index, static_cast<int>(object.position.vx), static_cast<int>(object.position.vy),
                                      static_cast<int>(object.position.vz)};
        ++index;
    }
    return found;
}

extern "C" int kf_game_find_pickups(KfTalker *pickups, int capacity) {
    return find_objects(MAP_OBJECT_OP_ITEM_PICKUP, pickups, capacity);
}

extern "C" int kf_game_find_save_points(KfTalker *points, int capacity) {
    return find_objects(MAP_OBJECT_OP_SAVE_POINT, points, capacity);
}

extern "C" void kf_game_map_cells(unsigned char *model_and_elevation) {
    for (const auto &row : pl_ext_7540.map_cells)
        for (const MapOccupancyCell &cell : row)
            for (const MapOccupancyLayer &layer : cell.layer) {
                *model_and_elevation++ = layer.object_index;
                *model_and_elevation++ = layer.elevation;
            }
}

namespace {
struct ThingUse {
    bool active, drawn;
};
ThingUse use_of(const Actor &actor) {
    return {actor.slot_state != ACTOR_SLOT_FREE, actor.lifecycle == ACTOR_LIFECYCLE_ACTIVE};
}
ThingUse use_of(const MapObject &object) {
    return {object.action != MAP_OBJECT_OP_NONE, object.object_id != OBJECT_NONE};
}
ThingUse use_of(const EffectRecord &effect) {
    const bool used = effect.type != EFFECT_SLOT_FREE;
    return {used, used};
}
ThingUse use_of(const MapPlacedEntry &picture) {
    const bool used = picture.model_index != MAP_PLACED_NONE;
    return {used, used};
}

template <class Record, int count>
int find_in(const Record (&table)[count], KfThing *things, int capacity) {
    static_assert(count <= KF_THING_CAPACITY);
    int found = 0, index = 0;
    for (const Record &record : table) {
        const ThingUse use = use_of(record);
        if ((use.active || use.drawn) && found < capacity)
            things[found++] = {index, use.active, use.drawn, static_cast<int>(record.position.vx),
                               static_cast<int>(record.position.vy), static_cast<int>(record.position.vz)};
        ++index;
    }
    return found;
}
} // namespace

extern "C" int kf_game_find_things(KfThingKind kind, KfThing *things, int capacity) {
    switch (kind) {
    case KF_THING_CREATURE: return find_in(actor_status.actors, things, capacity);
    case KF_THING_OBJECT: return find_in(map_objects_slots.objects, things, capacity);
    case KF_THING_EFFECT: return find_in(effect_status.records, things, capacity);
    case KF_THING_PICTURE: return find_in(scene_display_sys.map_placed_entries, things, capacity);
    case KF_THING_KIND_COUNT: break;
    }
    return 0;
}

extern "C" const char *kf_game_hold_item(int item) {
    if (cur_avatar_status.vitals.maximum_hp == 0)
        return "no area is loaded";
    if (item < 0 || item >= ITEM_ID_COUNT)
        return "no such item";
    event_map_object_interact(NULL, static_cast<s32>(item));
    return nullptr;
}

extern "C" KfCreature kf_game_wound_nearest(int damage) {
    const VECTOR &player = cur_avatar_status.camera_position;
    KfCreature nearest{-1, 0, 0, 0, 0};
    double best = 0;
    for (int index = 0; index < ACTOR_CAPACITY; ++index) {
        const Actor &actor = actor_status.actors[index];
        if (actor.lifecycle != ACTOR_LIFECYCLE_ACTIVE || actor.health == 0)
            continue;
        const double dx = actor.position.vx - player.vx;
        const double dz = actor.position.vz - player.vz;
        const double distance = dx * dx + dz * dz;
        if (nearest.actor >= 0 && distance >= best)
            continue;
        best = distance;
        nearest = {index, actor.health, static_cast<int>(actor.position.vx), static_cast<int>(actor.position.vy),
                   static_cast<int>(actor.position.vz)};
    }
    if (nearest.actor < 0)
        return nearest;
    if (damage > 0 && damage < nearest.hp)
        nearest.hp -= damage;
    actor_status.actors[nearest.actor].health = static_cast<u16>(nearest.hp);
    return nearest;
}

extern "C" const char *kf_game_teleport(int x, int z, int yaw) {
    if (cur_avatar_status.vitals.maximum_hp == 0)
        return "no area is loaded";
    cur_avatar_status.camera_position.vx = x;
    cur_avatar_status.camera_position.vz = z;
    cur_avatar_status.camera_rotation.angles[1] = static_cast<s16>(yaw & 0xFFF);
    cur_avatar_status.camera_rotation_target.angles[1] = static_cast<s16>(yaw & 0xFFF);
    player_sync_position_to_map();
    return nullptr;
}

extern "C" const char *kf_game_play_sound_at(int sound, int x, int z) {
    if (cur_avatar_status.vitals.maximum_hp == 0)
        return "no area is loaded";
    if (sound < 0 || sound >= AUDIO_SOUND_NONE)
        return "no such sound (0 to 254)";
    VECTOR position = cur_avatar_status.camera_position;
    position.vx = x;
    position.vz = z;
    return audio_play_spatial_default_range(sound, &position, AUDIO_VOLUME_MAX, 0) == AUDIO_PLAYED ? nullptr
                                                                                                  : "too far to hear";
}

extern "C" void kf_game_stop_music(void) { audio_stop_sequence(); }

extern "C" int kf_game_death_is_final(void) {
    // The game's own revival (player_update_frame's death arm) comes first.
    const bool revives = event_item_counters_table[enum_encode<u8>(ITEM_FULL_RESTORE)] != 0 &&
                         (cur_evt_state.control.fields.post_death_reload_flags & EVENT_POST_DEATH_RELOAD_ENABLED) != 0;
    return !revives;
}

extern "C" int kf_game_death_reload_slot(void) { return memory_card_loaded_slot; }

extern "C" int kf_game_player_level(void) { return cur_avatar_status.level; }

static const char *load_save(int slot) {
    if (slot < 1 || slot > 9)
        return "no such slot";
    memory_card_start();
    const s32 result = memory_card_read_slot(slot);
    memory_card_stop();
    if (result != CARD_READ_OK)
        return "the save could not be read";
    // As the death arm does before its own reload: effects may draw models the
    // region does not load.
    for (EffectRecord &effect : effect_status.records)
        effect.type = EFFECT_SLOT_FREE;
    // Out of the death reaction and its camera offsets; held at frame 31, the
    // fade has not begun.
    player_reset_view();
    // The in-game menu's load (player_handle_interaction_and_menu, MENU_RESULT_GAME_LOADED).
    player_restore_equipment_effects();
    const s32 resource = asset_status.active_resource_ids[0];
    player_reload_map_resources(resource, resource, resource, resource, resource, RESOURCE_REQUEST_KEEP);
    player_clear_motion();
    return nullptr;
}

extern "C" const char *kf_game_reload_save(int slot) {
    return cur_avatar_status.death_state == PLAYER_REACTION_DEATH ? load_save(slot) : "the player is not dead";
}

extern "C" const char *kf_game_load_save(int slot) {
    return cur_avatar_status.vitals.maximum_hp != 0 ? load_save(slot) : "no area is loaded";
}

extern "C" const char *kf_game_kill_player(void) {
    if (cur_avatar_status.vitals.maximum_hp == 0)
        return "no area is loaded";
    if (cur_avatar_status.death_state == PLAYER_REACTION_DEATH)
        return "the player is already dead";
    cur_avatar_status.vitals.current_hp = 0;
    player_death_begin(NULL);
    return nullptr;
}
