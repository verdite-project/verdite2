// GAME's half of the debug tools (kf/platform/debug_bridge.h). Compiled into
// GAME like an original unit, so it reads and writes the player and calls the
// game's own routines directly.
#include <kf/psx/libc.h>
#include <kf/platform/debug_bridge.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/callback.h>
#include <kf/game/card.h>
#include <kf/game/collision_cache.h>
#include <kf/game/event_counter.h>
#include <kf/game/map_cell.h>
#include <kf/game/menu.h>
#include <kf/game/game.h>
#include <kf/game/player.h>
#include <kf/lib/math.h>

namespace debug_tools {
enum class FieldKind : u8 { byte, half, signed_half, word };
struct StatField {
    u16 offset; // in PlayerState
    FieldKind kind;
    s32 lowest, highest;
};

#define STAT_FIELD(field, kind, lowest, highest) {__builtin_offsetof(PlayerState, field), FieldKind::kind, lowest, highest}
#define RATING(field) STAT_FIELD(field, half, 0, 0xFFFF)
// In KfStat's order. The maxima stay above 0: 0 is the game's "no player".
constexpr StatField stat_fields[] = {
    STAT_FIELD(experience, word, 0, PLAYER_EXPERIENCE_MAX),
    STAT_FIELD(next_level_experience, word, 0, 0x7FFFFFFF),
    STAT_FIELD(level, byte, 1, PLAYER_LEVEL_MAX),
    STAT_FIELD(vitals.current_hp, half, 0, 0xFFFF),
    STAT_FIELD(vitals.maximum_hp, half, 1, 0xFFFF),
    STAT_FIELD(vitals.current_mp, half, 0, 0xFFFF),
    STAT_FIELD(vitals.maximum_mp, half, 0, 0xFFFF),
    STAT_FIELD(gold, word, 0, 0x7FFFFFFF),
    STAT_FIELD(base_physical_power, half, 0, 0xFFFF),
    STAT_FIELD(base_magic, half, 0, 0xFFFF),
    STAT_FIELD(poison_timer, signed_half, 0, 0x7FFF),
    STAT_FIELD(curse_strength, signed_half, 0, 0x7FFF),
    STAT_FIELD(darkness_phase, signed_half, 0, 0x7FFF),
    STAT_FIELD(slow_timer, signed_half, 0, 0x7FFF),
    STAT_FIELD(paralysis_timer, signed_half, 0, 0x7FFF),
    RATING(physical_power), RATING(magic),
    RATING(attack_components[0]), RATING(attack_components[1]), RATING(attack_components[2]),
    RATING(attack_components[3]), RATING(attack_components[4]), RATING(attack_components[5]),
    RATING(attack_components[6]), RATING(attack_components[7]),
    RATING(combat_components[0]), RATING(combat_components[1]), RATING(combat_components[2]),
    RATING(combat_components[3]), RATING(combat_components[4]), RATING(combat_components[5]),
    RATING(combat_components[6]), RATING(combat_components[7]), RATING(combat_components[8])};
#undef RATING
#undef STAT_FIELD
static_assert(sizeof(stat_fields) / sizeof(stat_fields[0]) == KF_STAT_COUNT);
static_assert(KF_ITEM_COUNT == ITEM_ID_COUNT && KF_ITEM_GLYPHS == sizeof(MenuGlyphRow));

template <typename T> T load(const StatField &field) {
    return *reinterpret_cast<const T *>(reinterpret_cast<const u8 *>(&cur_avatar_status) + field.offset);
}
template <typename T> void store(const StatField &field, s32 amount) {
    *reinterpret_cast<T *>(reinterpret_cast<u8 *>(&cur_avatar_status) + field.offset) = static_cast<T>(amount);
}

s32 within(s32 amount, s32 lowest, s32 highest) {
    return amount < lowest ? lowest : amount > highest ? highest : amount;
}

// A view angle, -2048..2047; the game keeps them in 0..4095 or signed.
s32 signed_angle(s32 angle) { return ((angle + ANGLE_HALF_TURN) & ANGLE_WRAP_MASK) - ANGLE_HALF_TURN; }

void stop_walking() {
    cur_avatar_status.strafe_velocity = 0;
    cur_avatar_status.forward_velocity = 0;
    cur_avatar_status.movement_speed.unsigned_value = 0;
    cur_avatar_status.vertical_velocity = 0;
}

// The map layer the player is on, which lights the held weapon and is where
// an area load stands them; the walk sets it only as it moves them.
void move_player(s32 x, s32 y, s32 z) {
    constexpr s32 last_place = (MAP_WORLD_GRID_SIDE << MAP_CELL_POSITION_SHIFT) - 1;
    constexpr s32 step_up = 1280; // collision_probe_floor_height's
    VECTOR &position = cur_avatar_status.camera_position;
    position.vx = within(x, 0, last_place);
    position.vy = y;
    position.vz = within(z, 0, last_place);
    collision_sample_map_cell_layer(position.vx, position.vy - step_up, position.vz);
    cur_avatar_status.map_layer_index = COLLISION_CACHE_LAYER;
    player_update_collision_bounds();
}
} // namespace debug_tools
} // namespace kf_game

using namespace kf_game;

extern "C" KfDebugPlace kf_game_debug_place(void) {
    const VECTOR &position = cur_avatar_status.camera_position;
    const s16 *angles = cur_avatar_status.camera_rotation_target.angles;
    return {static_cast<int>(position.vx), static_cast<int>(position.vy), static_cast<int>(position.vz),
            static_cast<int>(debug_tools::signed_angle(angles[0])), angles[1] & ANGLE_WRAP_MASK,
            static_cast<int>(debug_tools::signed_angle(angles[2]))};
}

extern "C" void kf_game_debug_put(KfDebugPlace place) {
    const s32 angles[3] = {place.pitch, place.yaw & ANGLE_WRAP_MASK, place.roll};
    for (int axis = 0; axis < 3; ++axis) {
        cur_avatar_status.camera_rotation_target.angles[axis] = static_cast<s16>(angles[axis]);
        cur_avatar_status.camera_rotation.angles[axis] = static_cast<s16>(angles[axis]);
    }
    debug_tools::move_player(place.x, place.y, place.z);
    debug_tools::stop_walking();
    cur_avatar_status.vertical_motion_state = PLAYER_VERTICAL_GROUNDED;
    // As an area load does: creatures wake or sleep by the new distance now.
    cur_avatar_status.force_actor_lifecycle_refresh = TRUE;
}

extern "C" int kf_game_debug_snap_to_floor(void) {
    const VECTOR &position = cur_avatar_status.camera_position;
    const MapLayerMask layer = cur_avatar_status.map_layer_index == 0 ? MAP_LAYER_FIRST : MAP_LAYER_SECOND;
    const s32 floor =
        collision_sample_map_layer_height(layer, position.vx, position.vz, PLAYER_COLLISION_RADIUS, PLAYER_HEIGHT);
    debug_tools::move_player(position.vx, floor, position.vz);
    debug_tools::stop_walking();
    cur_avatar_status.vertical_motion_state = PLAYER_VERTICAL_GROUNDED;
    return static_cast<int>(floor);
}

extern "C" void kf_game_debug_fly_to(int x, int y, int z) {
    debug_tools::move_player(x, y, z);
    debug_tools::stop_walking();
}

extern "C" KfDebugView kf_game_debug_view(void) {
    const s16 *base = cur_avatar_status.camera_rotation_target.angles;
    const s16 *seen = cur_avatar_status.camera_rotation.angles;
    using debug_tools::signed_angle;
    return {static_cast<int>(signed_angle(base[0])), static_cast<int>(signed_angle(base[1])),
            static_cast<int>(signed_angle(seen[0])), static_cast<int>(signed_angle(seen[1]))};
}

extern "C" void kf_game_debug_set_view(KfDebugView view) {
    // Masked, as player_update_camera_rotation keeps them.
    cur_avatar_status.camera_rotation_target.angles[0] = static_cast<s16>(view.base_pitch & ANGLE_WRAP_MASK);
    cur_avatar_status.camera_rotation_target.angles[1] = static_cast<s16>(view.base_yaw & ANGLE_WRAP_MASK);
    cur_avatar_status.camera_rotation.angles[0] = static_cast<s16>(view.seen_pitch & ANGLE_WRAP_MASK);
    cur_avatar_status.camera_rotation.angles[1] = static_cast<s16>(view.seen_yaw & ANGLE_WRAP_MASK);
}

extern "C" KfDebugSteps kf_game_debug_steps(void) {
    const u32 held = cur_avatar_status.pad_buttons.current;
    const auto down = [held](u32 mask) { return (held & mask) != 0 ? 1 : 0; };
    return {down(pad_move_forward_mask) - down(pad_move_back_mask), down(pad_strafe_left_mask),
            down(pad_strafe_right_mask)};
}

extern "C" KfDebugEngine kf_game_debug_engine(void) {
    const PlayerState &player = cur_avatar_status;
    return {static_cast<int>(enum_encode<u8>(player.death_state)), player.death_transition_frame,
            static_cast<int>(memory_card_loaded_slot), static_cast<int>(player.movement_step_limit),
            static_cast<int>(player.turn_step_limit), player.forward_velocity, player.strafe_velocity,
            player.yaw_step, player.pitch_step, static_cast<unsigned int>(player.pad_buttons.current)};
}

extern "C" int kf_game_debug_player_dead(void) { return cur_avatar_status.death_state == PLAYER_REACTION_DEATH; }

extern "C" void kf_game_debug_forget_fatal_fall(void) { cur_avatar_status.fatal_fall_latch = FALSE; }

extern "C" int kf_game_debug_stat(KfStat stat) {
    using namespace debug_tools;
    if (stat < 0 || stat >= KF_STAT_COUNT)
        return 0;
    const StatField &field = stat_fields[stat];
    switch (field.kind) {
    case FieldKind::byte: return load<u8>(field);
    case FieldKind::half: return load<u16>(field);
    case FieldKind::signed_half: return load<s16>(field);
    case FieldKind::word: return static_cast<int>(load<s32>(field));
    }
    return 0;
}

extern "C" void kf_game_debug_set_stat(KfStat stat, int amount) {
    using namespace debug_tools;
    if (stat < 0 || stat >= KF_STAT_COUNT)
        return;
    const StatField &field = stat_fields[stat];
    const s32 kept = within(amount, field.lowest, field.highest);
    // The curse and the dark climb to a peak of their own before they fall:
    // the amount set is where they are, and they fall from there.
    if (stat == KF_STAT_CURSE)
        cur_avatar_status.curse_phase_limit = 0;
    if (stat == KF_STAT_DARK)
        cur_avatar_status.darkness_phase_limit = 0;
    switch (field.kind) {
    case FieldKind::byte: store<u8>(field, kept); break;
    case FieldKind::half: store<u16>(field, kept); break;
    case FieldKind::signed_half: store<s16>(field, kept); break;
    case FieldKind::word: store<s32>(field, kept); break;
    }
}

extern "C" void kf_game_debug_recalculate(void) { player_recalculate_combat_stats(); }

extern "C" int kf_game_debug_level_up(int times) {
    const int from = cur_avatar_status.level;
    for (int i = 0; i < times && cur_avatar_status.level < PLAYER_LEVEL_MAX; ++i) {
        // Past the cap no experience reaches the next level.
        if (cur_avatar_status.next_level_experience > PLAYER_EXPERIENCE_MAX)
            break;
        if (cur_avatar_status.experience < cur_avatar_status.next_level_experience)
            cur_avatar_status.experience = cur_avatar_status.next_level_experience;
        player_add_experience(0);
    }
    return cur_avatar_status.level - from;
}

extern "C" int kf_game_debug_item_count(int item) {
    return item >= 0 && item < ITEM_ID_COUNT ? event_item_counters_table[item] : 0;
}

extern "C" const unsigned char *kf_game_debug_item_glyphs(int item) {
    return menu_glyph_rows[debug_tools::within(item, 0, ITEM_ID_LAST)].codes;
}

extern "C" int kf_game_debug_give_item(int item) {
    if (item < 0 || item >= ITEM_ID_COUNT)
        return 0;
    return game_counter_increment(static_cast<ObjectId>(item)) == FALSE;
}
