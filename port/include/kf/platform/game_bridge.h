#ifndef KF_PLATFORM_GAME_BRIDGE_H
#define KF_PLATFORM_GAME_BRIDGE_H

// The port's view into GAME.EXE's state, served by port/game/bridge.cpp, which
// is compiled inside GAME with the game's own headers. Game thread only.

#ifdef __cplusplus
extern "C" {
#endif

struct KfGamePlayer {
    int in_area; // 0 until GAME has loaded an area and the player
    int region;  // the loaded region, 0 to 7
    int x, y, z; // world position; y grows downward
    int hp, max_hp, mp, max_mp;
    int yaw, pitch; // the camera's target angles, 4096 a turn
};
struct KfGamePlayer kf_game_player(void);
int kf_game_player_level(void);
// Whether the player holds a bow or the arbalest drawn (an arrow nocked, not
// yet loosed): the gyro aims then. Game thread.
int kf_game_bow_drawn(void);
// The bow as GAME holds it, for its rumble (bow_rumble.h's BowState).
struct KfBow {
    int held;   // the Bow or the Arbalest is equipped
    int loosed; // weapon_attack_mode 1
    int clock;  // weapon_attack_phase
};
struct KfBow kf_game_bow(void);
// For testing: equips a weapon the player holds, as the Equipment page does;
// null on success, else why not.
const char *kf_game_equip_weapon(int weapon_id);
// For testing: puts a spell (EffectKind) on the cast button with the magic and the charge it takes;
// null on success, else why not.
const char *kf_game_ready_spell(int spell);

// The regions with a code module (FDAT.T entries 2, 5, ... 23).
enum { KF_GAME_REGION_COUNT = 8 };

// Loads region through the game's own reload and puts the player on the
// region's objects. Only from kf_hook_game_between_updates. Returns NULL, or
// why it could not.
const char *kf_game_warp(int region);

// Opens the memory card save menu as using a save point does, and returns when
// the player leaves it. Only from kf_hook_game_between_updates. Returns NULL,
// or why it could not.
const char *kf_game_open_save_menu(void);

// Opens a shop as its keeper does after talking, and returns when the player
// leaves it. kind: 0 to 5, one of GAME's lists of what is sold. Only from
// kf_hook_game_between_updates. Returns NULL, or why it could not.
const char *kf_game_open_shop(int kind);
// The first map item held (in item order) shown as the ITEM page shows it,
// until a pad button; null, or why not (no area, dead, no map held).
const char *kf_game_open_map(void);
// For testing: the item's held count (event_item_counters_table) set to count;
// null, or why not.
const char *kf_game_set_item_count(int item, int count);
// For testing: the actors in use whose group starts with a talk script (the
// NPCs), up to capacity; returns how many were written.
struct KfTalker {
    int actor; // index in actor_status.actors
    int x, y, z;
};
int kf_game_find_talkers(struct KfTalker *talkers, int capacity);
// For testing: the map objects that are items to pick up, the same way
// (actor is the object's index in map_objects_slots.objects).
int kf_game_find_pickups(struct KfTalker *pickups, int capacity);
// For the map (kf/platform/area_map.h): the area's save points, the same way, and
// the floor plan: a model and an elevation for each of the 80 rows of z, 80 tiles
// and 2 layers, 25,600 bytes.
int kf_game_find_save_points(struct KfTalker *points, int capacity);
void kf_game_map_cells(unsigned char *model_and_elevation);
// For testing: the area's gold, up to capacity; returns how many were written.
struct KfGold {
    int object; // index in map_objects_slots.objects
    int amount;
    int shut; // in a chest that is not open
    int x, y, z;
};
int kf_game_find_gold(struct KfGold *piles, int capacity);
// What is in the area, a table of GAME's at a time: its creatures (people too), its
// objects (doors, chests, items), effects and spells in flight, and flat pictures
// such as flames. Up to capacity; returns how many were written.
enum KfThingKind { KF_THING_CREATURE, KF_THING_OBJECT, KF_THING_EFFECT, KF_THING_PICTURE, KF_THING_KIND_COUNT };
enum { KF_THING_CAPACITY = 396 }; // of the largest table
struct KfThing {
    int index; // in its table
    int active; // GAME updates it; fixed props are drawn and not active
    int drawn;  // while an area loads, an object can still be the last area's: then no object is active
    int x, y, z;
};
int kf_game_find_things(enum KfThingKind kind, struct KfThing *things, int capacity);
// For testing: how full GAME's fixed pools were in the last picture. What asks a full one goes
// without: a swing draws no weapon, a creature stands still or makes no sound.
struct KfPool {
    int used, room;
};
struct KfPools {
    struct KfPool animations; // posed models: creatures, objects, effects, the weapon
    struct KfPool heap_bytes; // their vertices, mostly
    struct KfPool model_bytes, sound_banks; // of what is in view; more is kept while there is room
    struct KfPool effects, packet_bytes, disc_requests;
    struct KfPool voices; // sound effects; when all are taken the least important stops, as on the console
};
struct KfPools kf_game_pools(void);
// For testing: holds an item up as a pickup does, until a pad button, and gives
// it. Only from kf_hook_game_between_updates. Null, or why not.
const char *kf_game_hold_item(int item);
// For testing: the live creature nearest the player, damage taken off its HP
// as a hit takes it, but never the last; actor is -1 when there is none.
struct KfCreature {
    int actor; // index in actor_status.actors
    int hp;    // after the damage
    int x, y, z;
};
struct KfCreature kf_game_wound_nearest(int damage);
// For testing: the player moved to (x, z), facing yaw, and placed on the map
// as an area load places them; null, or why not.
const char *kf_game_teleport(int x, int z, int yaw);
// For testing: a sound effect (0 to 254) played as one from (x, z) at the
// player's height is, at full volume; null, or why not.
const char *kf_game_play_sound_at(int sound, int x, int z);
// For testing: stops the area's music, so an effect can be measured alone.
void kf_game_stop_music(void);

// For testing the text: a message picture as reading a sign shows it (archive 3
// TALK.T or 6 ITEM.T), returning when it is dismissed; and a short message in
// play, with the amount for the one that has one (21, GOLD). Only from
// kf_hook_game_between_updates. NULL, or why not.
const char *kf_game_show_message(int archive, int entry);
const char *kf_game_show_notice(int id, int amount);

// Kills the player as a hit that takes the last HP does (player_death_begin).
// Only from kf_hook_game_between_updates. Returns NULL, or why it could not.
const char *kf_game_kill_player(void);

// Whether nothing in the game will revive a dead player (the full-restore item).
int kf_game_death_is_final(void);

// The memory card slot (1 to 3) a dead player's save can be reloaded from: the
// one last saved to or loaded this session, or 0.
int kf_game_death_reload_slot(void);

// Reloads slot as the in-game menu's load does, out of the death sequence.
// Only from kf_hook_game_between_updates. Returns NULL, or why it could not
// (the player is then still dead, and the game goes on as it would have).
const char *kf_game_reload_save(int slot);
// The same for a player who is alive, as the menu's Load does it: an area is loaded.
const char *kf_game_load_save(int slot);

#ifdef __cplusplus
}
#endif

#endif // KF_PLATFORM_GAME_BRIDGE_H
