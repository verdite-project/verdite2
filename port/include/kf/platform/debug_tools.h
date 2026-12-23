#ifndef KF_PLATFORM_DEBUG_TOOLS_H
#define KF_PLATFORM_DEBUG_TOOLS_H

// The debug tools, Verdite2's kf2debug mod built in: invincibility, noclip
// flight, bookmarks, the character's stats and the items. Off unless
// debug.enabled, and then every switch starts off. The panel, the hotkeys and
// the agent all come through here: switches flip at once, and what changes the
// player or runs the game's own routines waits for the player's next update.
// Game thread throughout (the host's events are pumped there).
//
// The panel (port/src/interface/debug_panel.h) has Shift+F2. The keys, with
// debug.hotkeys: F3 noclip, Shift+F4 invincibility, F5 and F6
// keep and restore bookmark 1, F7 snap to the floor, Shift+F8 back to where the
// flight began, V (or the pad's mute button) film mode. In flight: Space up, Left Ctrl
// down, Left Shift fast; on a pad R1, L1 and L3.

#include <kf/platform/bookmarks.h>
#include <kf/platform/debug_bridge.h>
#include <kf/platform/item_names.h>
#include <kf/platform/noclip.h>
#include <kf/platform/types.h>

#include <span>
#include <string>
#include <vector>

namespace kf {
struct DebugOptions {
    bool enabled = false;          // debug.enabled
    bool hotkeys = true;           // debug.hotkeys
    float speed_multiplier = 2.0f; // debug.speed_multiplier: walk and turn, while DebugSwitch::speed is on
    FlightOptions flight;
};
// At start: folder is where the bookmarks are kept; "" keeps them for this run only.
void debug_tools_start(const DebugOptions &options, const std::string &folder);
// The options as they are now. Turned off, every switch goes off with them.
void debug_tools_set_options(const DebugOptions &options);
bool debug_tools_enabled();

enum class DebugSwitch : u8 {
    invincible,   // no HP loss and no death by any route
    infinite_mp,  // MP held at its most
    peaceful,     // creatures act as if the player were across the map
    speed,        // walk and turn at speed_multiplier
    noclip,       // flight through walls
    cinematic,    // flight and view trail the input
    lock_ratings, // the ratings held at what they are now, against the game's rework
    count
};
const char *debug_switch_name(DebugSwitch which);  // the agent's: "infinite_mp"
const char *debug_switch_label(DebugSwitch which); // the player's: "Infinite MP"
bool debug_switch_on(DebugSwitch which);
void debug_set_switch(DebugSwitch which, bool on);
// Noclip, cinematic and peaceful together: all on, or all off when they are.
void debug_toggle_film_mode();

// What waits for the player's next update.
void debug_save_bookmark(int slot); // 0 to bookmark_count - 1
void debug_restore_bookmark(int slot);
void debug_clear_bookmark(int slot);
const Bookmarks &debug_bookmarks();
void debug_move_to(s32 x, s32 y, s32 z);
void debug_snap_to_floor();
void debug_return_to_entry(); // where the last flight began
std::string debug_entry_text(); // that place, and how far the player is from it; "" with no flight yet
void debug_warp(int region);  // 0 to 7: the game's own area load, before its next update
void debug_full_heal();
void debug_cure_conditions();
void debug_level_up(int times);
void debug_recalculate();
void debug_give_item(int item, int times);
void debug_give_all_items(); // one of each the player does not hold
void debug_clear_items();

struct DebugStat {
    KfStat stat;
    const char *key;   // "hp", "defense.fire": the agent's name for it
    const char *group; // "Progress", "Vitals", ...
    const char *name;  // for the panel
};
std::span<const DebugStat> debug_stats();
// A rating set while lock_ratings is on is held at the new amount.
void debug_set_stat(KfStat stat, int amount);

// The names and categories of the game's items, read out of the running game.
const std::vector<std::string> &debug_item_names();
std::vector<ItemCategory> debug_item_categories();
void debug_set_item_count(int item, int count); // 0 to 255

// What the last request did, for the panel and the agent: "gave 2 items". Each is also a notice
// on the screen (kf/platform/interface.h), but in film mode, which keeps the picture clean.
const std::string &debug_status();

// From the host: a key or a gamepad button went down. True when the debug tools
// took it, so the game does not also see it.
struct DebugKeyPress {
    u32 key; // an SDL keycode
    bool shift;
};
bool debug_tools_key_down(DebugKeyPress press);
void debug_tools_pad_button_down(int button); // an SDL_GamepadButton
}

#endif // KF_PLATFORM_DEBUG_TOOLS_H
