#ifndef KF_PLATFORM_GEAR_COMPARE_H
#define KF_PLATFORM_GEAR_COMPARE_H

/* Gear comparison: beside the equip prompt, the combat stats an item would
   change, now and after, in the game's font and window. Verdite2's GearCompare,
   on the decomp. GAME's side (port/game/gear_compare.cpp) gets "after" from the
   game's own player_recalculate_combat_stats with the candidate in its slot,
   puts everything back, and draws the rows this chooses. Plain C: GAME's
   freestanding code includes it. Game thread. */

#ifdef __cplusplus
extern "C" {
#endif

/* The stats player_recalculate_combat_stats rebuilds, as the status page
   shows them. */
enum {
    KF_GEAR_POWER = 0,   /* STR POWER */
    KF_GEAR_MAGIC = 1,   /* MAG POWER */
    KF_GEAR_ATTACK = 2,  /* offense: 8, attack_components */
    KF_GEAR_DEFENSE = 10, /* defense: 9, combat_components */
    KF_GEAR_STAT_COUNT = 19
};
typedef struct KfGearStats {
    int values[KF_GEAR_STAT_COUNT];
} KfGearStats;

enum { KF_GEAR_ROW_STAT, KF_GEAR_ROW_OFFENSE, KF_GEAR_ROW_DEFENSE, KF_GEAR_ROW_TOTAL };
typedef struct KfGearRow {
    int kind;
    int stat; /* KF_GEAR_ROW_STAT: the stat's index */
    int before, after;
} KfGearRow;

/* The rows to show: each stat that changes, power and magic first, then the
   offense and the defense stats under their headings, each group with its
   total. Returns how many were written, 0 when nothing changes; -1 when the
   comparison is off (gameplay.gear_compare). */
int kf_gear_compare_rows(const KfGearStats *before, const KfGearStats *after, KfGearRow *rows, int capacity);

#ifdef __cplusplus
}

namespace kf {
struct GearCompareOptions {
    bool enabled = true; /* gameplay.gear_compare */
};
void gear_compare_set_options(const GearCompareOptions &options);
}
#endif

#endif /* KF_PLATFORM_GEAR_COMPARE_H */
