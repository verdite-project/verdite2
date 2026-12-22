#ifndef KF_PLATFORM_DEBUG_BRIDGE_H
#define KF_PLATFORM_DEBUG_BRIDGE_H

// GAME's side of the debug tools (kf/platform/debug_tools.h), served by
// port/game/debug_tools.cpp inside GAME. Game thread only. Reading is safe
// whenever an area is up; whatever changes the player's place or runs the
// game's own routines is called from kf_hook_player_updated.

#ifdef __cplusplus
extern "C" {
#endif

// The player's place and base view angles (4096 a turn; pitch grows looking
// down, yaw turning left).
struct KfDebugPlace {
    int x, y, z;
    int pitch, yaw, roll;
};
struct KfDebugPlace kf_game_debug_place(void);
// Stands the player there facing so, with no motion left.
void kf_game_debug_put(struct KfDebugPlace place);
// Puts the player's feet on the floor of the layer they are on, where walking
// there would; returns its height.
int kf_game_debug_snap_to_floor(void);

// One update of flight: the player held at the point, with no walk and no fall.
void kf_game_debug_fly_to(int x, int y, int z);
// The base angles, and the picture's (base plus the game's bob, recoil and so on).
struct KfDebugView {
    int base_pitch, base_yaw;
    int seen_pitch, seen_yaw;
};
struct KfDebugView kf_game_debug_view(void);
void kf_game_debug_set_view(struct KfDebugView view);
// The movement buttons as the game reads them: -1, 0 or 1 each.
struct KfDebugSteps {
    int forward;
    int left, right; // the strafe buttons, 0 or 1
};
struct KfDebugSteps kf_game_debug_steps(void);

// What the panel's State page reads of the game's own workings.
struct KfDebugEngine {
    int reaction;     // PlayerReaction: what the player is going through
    int death_frame;
    int save_slot;    // last saved to or loaded, 0 for none
    int walk_limit, turn_limit; // this update's
    int forward, strafe, turn, pitch; // velocities
    unsigned int pad; // the pad word
};
struct KfDebugEngine kf_game_debug_engine(void);

int kf_game_debug_player_dead(void);
// Forgets a fall the game marked as fatal while the player could not die.
void kf_game_debug_forget_fatal_fall(void);

// The character, field by field. The ratings (from KF_STAT_STR_POWER on) are
// what the game works out from the base attributes and the equipment, again at
// every change of either; the others are the character's own.
enum KfStat {
    KF_STAT_EXPERIENCE,
    KF_STAT_NEXT_LEVEL_EXPERIENCE,
    KF_STAT_LEVEL,
    KF_STAT_HP,
    KF_STAT_MAX_HP,
    KF_STAT_MP,
    KF_STAT_MAX_MP,
    KF_STAT_GOLD,
    KF_STAT_BASE_STRENGTH,
    KF_STAT_BASE_MAGIC,
    KF_STAT_POISON,
    KF_STAT_CURSE,
    KF_STAT_DARK,
    KF_STAT_SLOW,
    KF_STAT_PARALYZE,
    KF_STAT_STR_POWER,
    KF_STAT_MAG_POWER,
    KF_STAT_OFFENSE_SLASH,
    KF_STAT_OFFENSE_CHOP,
    KF_STAT_OFFENSE_STAB,
    KF_STAT_OFFENSE_HOLY,
    KF_STAT_OFFENSE_FIRE,
    KF_STAT_OFFENSE_EARTH,
    KF_STAT_OFFENSE_WIND,
    KF_STAT_OFFENSE_WATER,
    KF_STAT_DEFENSE_SLASH,
    KF_STAT_DEFENSE_CHOP,
    KF_STAT_DEFENSE_STAB,
    KF_STAT_DEFENSE_POISON,
    KF_STAT_DEFENSE_DARK,
    KF_STAT_DEFENSE_FIRE,
    KF_STAT_DEFENSE_EARTH,
    KF_STAT_DEFENSE_WIND,
    KF_STAT_DEFENSE_WATER,
    KF_STAT_COUNT
};
int kf_game_debug_stat(enum KfStat stat);
void kf_game_debug_set_stat(enum KfStat stat, int amount); // within the field's own range
// The game's own rework of the ratings.
void kf_game_debug_recalculate(void);
// The game's own level-up, one level at a time, topping the experience up
// first; returns how many levels were gained.
int kf_game_debug_level_up(int times);

enum { KF_ITEM_COUNT = 120, KF_ITEM_GLYPHS = 24 };
int kf_game_debug_item_count(int item);
// The item's name in the game's glyph codes, KF_ITEM_GLYPHS of them.
const unsigned char *kf_game_debug_item_glyphs(int item);
// The game's own hand-over of one item, with its limit of 99; 0 when refused.
int kf_game_debug_give_item(int item);

#ifdef __cplusplus
}
#endif

#endif // KF_PLATFORM_DEBUG_BRIDGE_H
