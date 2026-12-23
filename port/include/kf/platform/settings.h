#ifndef KF_PLATFORM_SETTINGS_H
#define KF_PLATFORM_SETTINGS_H

// settings.json in the user folder: the port's options, read at start and
// written when the player changes one. A missing file, a missing key or a value
// of the wrong type or out of range is the option's default. Each option's key
// is its dotted path ("controls.analog.turn_sensitivity"); a new option is a
// field here and a row in settings.cpp's tables.
//
// Only what the player changed is ever written, an option at its default has no
// key, and keys this build does not know stay. Game thread.

#include <kf/audio/sound_options.h>
#include <kf/platform/analog.h>
#include <kf/platform/area_map.h>
#include <kf/platform/bow_rumble.h>
#include <kf/platform/conversation.h>
#include <kf/platform/cursor_memory.h>
#include <kf/platform/death_reload.h>
#include <kf/platform/debug_tools.h>
#include <kf/platform/enemy_turn.h>
#include <kf/platform/gear_compare.h>
#include <kf/platform/gold_pickup.h>
#include <kf/platform/shortcuts.h>
#include <kf/platform/hit_flash.h>
#include <kf/platform/interface_options.h>
#include <kf/platform/item_turn.h>
#include <kf/platform/key_bindings.h>
#include <kf/platform/mouse_look.h>
#include <kf/text/lettering.h>
#include <kf/platform/save_states.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace kf {
struct DisplayOptions {
    // The window: covering the screen or not, and how. borderless alone does
    // nothing, and is kept for the next time fullscreen is turned on.
    bool fullscreen = true; // as main starts
    bool borderless = false; // a window over the desktop, not a display mode of its own
    // Pictures shown a second. The world updates 15 times a second whatever this is: more are
    // drawn between two updates, from where things are on the way from one to the next.
    static constexpr int original_frame_rate = 15; // each update's picture, as it is
    static constexpr int uncapped_frame_rate = 0;
    int frame_rate = 60;
    // The renderer's resolution as a multiple of the console's (renderer.h).
    int resolution_scale = 4;
    // Widescreen: console columns added each side of the original 320 (the
    // picture is (320 + 2 * margin) x 240 at 4:3 pixels). "4:3" 0, "16:10" 32,
    // "16:9" 53 (the default, as main has it), "21:9" 120.
    int margin_columns = 53;
    // In widescreen, the HUD keeps its place against the picture's edges.
    bool hud_at_edges = false;
    // Shading and blending at 8 bits a channel; off, the console's 5, and its dither or not.
    bool true_color = true;
    bool dither = false;
    // The picture averaged back to 240 lines from the resolution it is drawn at; a CRT's look.
    bool downsample = false;
    bool crt = false;
};

enum class AmbientOcclusion : u8 { off, low, medium, high };
// Where the fog is measured: at each corner, or at each pixel by its depth or its distance.
enum class FogMeasure : u8 { corners, depth, distance };
// How the world is drawn, main's defaults (its patches/PortSettings.cs).
struct GraphicsOptions {
    bool mipmaps = true;
    int anisotropy = 16;          // samples, over the mipmaps; 1: none
    bool pixel_lighting = true;   // the game's lights at each pixel, not each corner
    AmbientOcclusion ambient_occlusion = AmbientOcclusion::medium;
    FogMeasure fog = FogMeasure::distance;
    bool perspective = true;      // textures
    float render_distance = 10.5f; // the furthest map cell drawn, in cells; the original 10.5
    float enhancement_distance = 0; // map cells of view depth past which the world is drawn the original way; 0: nowhere
    bool even_fog = true;         // a map tile's light and fog blend into its neighbours'
    bool waves = true;            // the water's swell and ripples
    bool reflections = true;      // level water mirrors the world
    bool glowing_spells = true;   // spells and fires in the air light the world; needs pixel_lighting
    bool murk = false;            // the deeper the water, the less is seen through it
    bool subpixel = true;         // corners keep their fractions
    bool depth_buffer = true;     // needs perspective
};

struct Settings {
    GraphicsOptions graphics;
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
    SoundOptions sound;
    DebugOptions debug;
    HitFlashOptions hit_flash;
    GoldPickupOptions gold_pickup;
    ShortcutOptions shortcuts;
    AreaMapOptions map;
    TextOptions text;
    InterfaceOptions interface;
    bool pause_in_background = true; // gameplay.pause_in_background: still and silent without the focus
    SaveStateOptions save_states;
    KeyLists keys; // controls.keys: the player's keys for the pad buttons they name
    KeyLists buttons; // controls.buttons: the player's gamepad buttons, likewise
    std::string gamepad; // controls.gamepad: the model played with (host.h's GamepadDevice), or "" for the first found
    std::string map_key = "M"; // controls.map_key: an SDL key name, or "" for none
    std::string disc_image; // disc.image: the image the player chose, or "" before they have
};

// Before host_start: reads path, the file later changes are saved to, then the
// environment variables that override it for this run (KF_LANGUAGE, KF_FONT, KF_SPU_INTERP, KF_REVERB,
// KF_POSAUDIO). Returns
// what it could not use, one line each ("settings.json: not JSON"), for the log.
std::vector<std::string> settings_load(const std::string &path);
struct SettingsRead {
    Settings settings;
    std::vector<std::string> problems; // what could not be used, one line each
};
// Parses settings.json's text, starting from the defaults. No files, so it
// tests on its own.
SettingsRead settings_parse(const std::string &text);
// What the game runs with now, saved or not.
const Settings &settings();

// apply hands the options to the features they belong to: called now, and again
// after every change.
void settings_on_change(void (*apply)(const Settings &));

// A page of settings: its changes are tried live, then kept or put back.
void settings_try(const Settings &wanted); // live, not saved
bool settings_unsaved();                   // something tried differs from what is saved
// Saves what was tried. Returns why it could not, or nothing; the changes then
// stay live and unsaved.
[[nodiscard]] std::optional<std::string> settings_keep();
void settings_put_back();

// One change made outside a page (a key): live and saved at once, and what a
// page is trying stays unsaved. Returns why it could not be saved, or nothing.
[[nodiscard]] std::optional<std::string> settings_change(const std::function<void(Settings &)> &change);
// The same for one option by its key, its value as settings.json has it ("true",
// "\"16:9\""): for the agent. A value the file could not hold is refused.
[[nodiscard]] std::optional<std::string> settings_change_key(const std::string &key, const std::string &json);
}

#endif // KF_PLATFORM_SETTINGS_H
