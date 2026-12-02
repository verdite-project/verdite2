#ifndef KF_PLATFORM_SETTINGS_H
#define KF_PLATFORM_SETTINGS_H

// settings.json in the user folder: the port's options, read at start. A
// missing file, a missing key or a value of the wrong type or out of range is
// the option's default; the file is never written until a settings page needs
// it. Each option's key is its dotted path ("controls.analog.turn_sensitivity").

#include <kf/platform/analog.h>
#include <kf/platform/bow_rumble.h>
#include <kf/platform/conversation.h>
#include <kf/platform/cursor_memory.h>
#include <kf/platform/death_reload.h>
#include <kf/platform/enemy_turn.h>
#include <kf/platform/gear_compare.h>
#include <kf/platform/item_turn.h>
#include <kf/platform/key_bindings.h>
#include <kf/platform/mouse_look.h>

#include <string>
#include <vector>

namespace kf {
struct DisplayOptions {
    // The renderer's resolution as a multiple of the console's (renderer.h).
    int resolution_scale = 4;
    // Widescreen: console columns added each side of the original 320 (the
    // picture is (320 + 2 * margin) x 240 at 4:3 pixels). "4:3" 0, "16:10" 32,
    // "16:9" 53, "21:9" 120.
    int margin_columns = 0;
    // In widescreen, the HUD keeps its place against the picture's edges.
    bool hud_at_edges = true;
    // Shading and blending at 8 bits a channel, without the console's dither.
    bool true_color = true;
};

struct Settings {
    DisplayOptions display;
    AnalogOptions analog;
    MouseLookOptions mouse;
    DeathReloadOptions death_reload;
    EnemyTurnOptions enemy_turn;
    CursorMemoryOptions cursor_memory;
    ConversationOptions conversation;
    ItemTurnOptions item_turn;
    BowRumbleOptions bow_rumble;
    GearCompareOptions gear_compare;
    KeyLists keys; // controls.keys: the player's keys for the pad buttons they name
    KeyLists buttons; // controls.buttons: the player's gamepad buttons, likewise
    std::string map_key = "M"; // controls.map_key: an SDL key name, or "" for none
};

// Main thread, before host_start: reads path and applies every option. Returns
// what it could not use, one line each ("settings.json: not JSON"), for the log.
std::vector<std::string> settings_load(const std::string &path);
struct SettingsRead {
    Settings settings;
    std::vector<std::string> problems; // what could not be used, one line each
};
// Parses settings.json's text, starting from the defaults. No files, so it
// tests on its own.
SettingsRead settings_parse(const std::string &text);
const Settings &settings();
}

#endif // KF_PLATFORM_SETTINGS_H
