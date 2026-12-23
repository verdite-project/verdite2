#include "settings_options.h"

#include <kf/platform/binding_rows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <utility>

namespace kf {
namespace {
using verdite::OptionKind;
using verdite::OptionPage;
using verdite::OptionRow;
using verdite::OptionSection;
using verdite::OptionState;
using verdite::OptionValue;

using Usable = bool (*)(const Settings &);
struct Condition {
    Usable met;
    const char *otherwise; // why the row is dim
};
struct Text {
    const char *id, *label, *help;
};
struct Span {
    double min, max, step;
    const char *format;
};
struct Named {
    int value;
    const char *label;
};

// Makes the rows, each reading and changing the settings through one access.
class RowMaker {
public:
    explicit RowMaker(std::shared_ptr<const SettingsAccess> access) : access_(std::move(access)) {}

    OptionRow toggle(const Text &text, bool &(*field)(Settings &), Condition condition = {}) const {
        OptionRow row = start(text, OptionKind::Toggle, condition);
        row.get = [access = access_, field] {
            Settings now = access->now();
            return OptionValue(field(now));
        };
        row.set = [access = access_, field](const OptionValue &value) {
            access->change([field, on = std::get<bool>(value)](Settings &s) { field(s) = on; });
        };
        return row;
    }
    // scale: what the settings hold for a shown 1.
    OptionRow number(const Text &text, float &(*field)(Settings &), const Span &span, Condition condition = {},
                     double scale = 1) const {
        OptionRow row = start(text, OptionKind::Number, condition);
        row.min = span.min, row.max = span.max, row.step = span.step, row.format = span.format;
        row.get = [access = access_, field, scale] {
            Settings now = access->now();
            return OptionValue(static_cast<double>(field(now)) / scale);
        };
        row.set = [access = access_, field, scale](const OptionValue &value) {
            access->change(
                [field, to = static_cast<float>(std::get<double>(value) * scale)](Settings &s) { field(s) = to; });
        };
        return row;
    }
    OptionRow choice(const Text &text, std::initializer_list<Named> choices, int (*get)(const Settings &),
                     void (*set)(Settings &, int), Condition condition = {}) const {
        OptionRow row = start(text, OptionKind::Choice, condition);
        for (const Named &each : choices)
            row.choices.push_back({OptionValue(static_cast<double>(each.value)), each.label});
        row.get = [access = access_, get] { return OptionValue(static_cast<double>(get(access->now()))); };
        row.set = [access = access_, set](const OptionValue &value) {
            access->change(
                [set, to = static_cast<int>(std::lround(std::get<double>(value)))](Settings &s) { set(s, to); });
        };
        return row;
    }
    OptionRow action(const Text &text, std::function<void()> run) const {
        OptionRow row = start(text, OptionKind::Action, {});
        row.run = std::move(run);
        return row;
    }
    OptionRow change(const Text &text, void (*made)(Settings &)) const {
        return action(text, [access = access_, made] { access->change(made); });
    }
    OptionRow binding(const BindingRow &control) const {
        OptionRow row;
        row.id = binding_id(control);
        row.kind = OptionKind::Status;
        row.label = control.label;
        if (!control.does.empty())
            row.label.append(": ").append(control.does);
        row.help = "Confirm, or a click, on a slot, then press what you want "
                   "there. Delete empties it. What the buttons do "
                   "is the default: King's Field has a control configuration "
                   "screen of its own, and remapping there moves "
                   "them.";
        row.get = [] { return OptionValue(std::string()); };
        return row;
    }
    std::vector<OptionRow> bindings(BindingList list) const {
        std::vector<OptionRow> made;
        for (const BindingRow &row : binding_rows())
            if (row.list == list)
                made.push_back(binding(row));
        return made;
    }

private:
    OptionRow start(const Text &text, OptionKind kind, Condition condition) const {
        OptionRow row;
        row.id = text.id, row.kind = kind, row.label = text.label, row.help = text.help;
        if (condition.met)
            row.state = [access = access_, condition] {
                const bool met = condition.met(access->now());
                return OptionState{true, met, met ? "" : condition.otherwise};
            };
        return row;
    }
    std::shared_ptr<const SettingsAccess> access_;
};

constexpr Condition needs_perspective = {[](const Settings &s) { return s.graphics.perspective; },
                                         "Needs Perspective-correct textures."};
constexpr Condition needs_pixel_lighting = {[](const Settings &s) { return s.graphics.pixel_lighting; },
                                            "Needs Per-pixel lighting."};
constexpr Condition needs_shortcuts = {[](const Settings &s) { return s.shortcuts.enabled; }, "Needs Shortcuts."};
constexpr Condition needs_reload = {[](const Settings &s) { return s.death_reload.enabled; },
                                    "Needs Reload the last save on death."};
constexpr Condition needs_cursor_memory = {[](const Settings &s) { return s.cursor_memory.enabled; },
                                           "Needs Cursor memory."};
constexpr Condition needs_dialogue = {[](const Settings &s) { return s.conversation.enabled; }, "Needs NPC dialogue."};
constexpr Condition needs_wide_picture = {[](const Settings &s) { return s.display.margin_columns != 0; },
                                          "Needs a wide picture."};
constexpr Condition needs_right_stick = {[](const Settings &s) { return s.analog.mode != StickMode::tank; },
                                         "Not used by the 3D controls."};
constexpr Condition needs_acceleration = {
    [](const Settings &s) { return s.analog.mode != StickMode::tank && s.analog.look_acceleration; },
    "Needs Look acceleration."};

constexpr Condition needs_look_ease = {
    [](const Settings &s) { return s.analog.mode != StickMode::tank && s.analog.look_ease; },
    "Needs Stick eases in and out."};

OptionSection updates_section(const RowMaker &rows, const std::shared_ptr<const SettingsAccess> &access) {
    OptionSection section{
        "Updates",
        {rows.toggle({"interface.update_check", "Check for updates",
                      "Asks GitHub for a newer release as the game starts, at most once an hour. Nothing is downloaded."},
                     [](Settings &s) -> bool & { return s.interface.update_check; })}};
    if (access->newer_release.empty())
        return section;
    OptionRow page = rows.action({"interface.download_page", "Get the newer release",
                                  "A newer release is out. This opens its page in your browser."},
                                 [access] { access->open_download_page(); });
    page.label = "Get Verdite2 " + access->newer_release;
    section.rows.push_back(std::move(page));
    return section;
}

OptionPage interface_page(const RowMaker &rows, const std::shared_ptr<const SettingsAccess> &access) {
    return {"Interface",
            {{"",
              {rows.choice({"interface.language", "Interface language",
                            "The language of these windows and the setup. The game's own is Language, on the Gameplay "
                            "page."},
                           {{0, "English"}, {1, "Português (Brasil)"}, {2, "Español (Latinoamérica)"}},
                           [](const Settings &s) { return static_cast<int>(s.interface.language); },
                           [](Settings &s, int value) {
                               s.interface.language = static_cast<InterfaceLanguage>(value);
                           }),
               rows.choice({"interface.accent", "Accent colour", "Titles, values and what is chosen."},
                           {{0, "Gold"}, {1, "Blue"}, {2, "Purple"}, {3, "Crimson"}, {4, "Emerald"}, {5, "Amber"},
                            {6, "Teal"}, {7, "Slate"}},
                           [](const Settings &s) { return static_cast<int>(s.interface.accent); },
                           [](Settings &s, int value) { s.interface.accent = static_cast<InterfaceAccent>(value); }),
               rows.choice({"interface.background", "Background colour", "The windows, and the text to go with them."},
                           {{0, "Navy"}, {1, "Dark"}, {2, "Black"}, {3, "Gray"}, {4, "Light"}},
                           [](const Settings &s) { return static_cast<int>(s.interface.background); },
                           [](Settings &s, int value) {
                               s.interface.background = static_cast<InterfaceBackground>(value);
                           }),
               rows.toggle({"interface.show_fps", "Show FPS", "Pictures shown a second, at the top left."},
                           [](Settings &s) -> bool & { return s.interface.show_fps; }),
               rows.number({"interface.scale", "UI scale", "Scales the whole interface."},
                           [](Settings &s) -> float & { return s.interface.scale; }, {0.5, 3, 0.05, "%.2fx"})}},
             {"Debug tools",
              {rows.toggle({"debug.enabled", "Debug tools",
                            "Noclip, invincibility, warps, the character and the items. Shift+F2 opens their panel."},
                           [](Settings &s) -> bool & { return s.debug.enabled; })}},
             updates_section(rows, access)}};
}

int window_mode(const Settings &s) { return !s.display.fullscreen ? 0 : s.display.borderless ? 2 : 1; }
void set_window_mode(Settings &s, int mode) {
    s.display.fullscreen = mode != 0;
    if (s.display.fullscreen) // windowed keeps how the screen was covered, for F11
        s.display.borderless = mode == 2;
}
int shading(const Settings &s) { return s.display.true_color ? 2 : s.display.dither ? 0 : 1; }
void set_shading(Settings &s, int value) {
    s.display.true_color = value == 2;
    s.display.dither = value == 0;
}
// The mipmaps alone are 1, neither they nor the anisotropic samples 0.
int texture_filter(const Settings &s) { return s.graphics.mipmaps ? s.graphics.anisotropy : 0; }
void set_texture_filter(Settings &s, int value) {
    s.graphics.mipmaps = value != 0;
    s.graphics.anisotropy = std::max(value, 1);
}

OptionSection picture_section(const RowMaker &rows) {
    return {"Picture",
            {rows.choice({"display.fullscreen", "Display mode",
                          "Borderless covers the screen as a window the desktop "
                          "presents. F11 switches between the window "
                          "and the whole screen."},
                         {{0, "Windowed"}, {1, "Fullscreen"}, {2, "Borderless"}}, window_mode, set_window_mode),
             rows.choice(
                 {"display.resolution_scale", "Render scale",
                  "Internal resolution multiplier. 1x is the original PSX output."},
                 {{1, "1x (240p)"},
                  {2, "2x (480p)"},
                  {3, "3x (720p)"},
                  {4, "4x (960p)"},
                  {5, "5x (1200p)"},
                  {6, "6x (1440p)"},
                  {7, "7x (1680p)"},
                  {8, "8x (1920p)"}},
                 [](const Settings &s) { return s.display.resolution_scale; },
                 [](Settings &s, int value) { s.display.resolution_scale = value; }),
             rows.choice(
                 {"display.aspect", "Aspect ratio", "How wide the picture is. 4:3 is the original's."},
                 {{0, "4:3"}, {32, "16:10"}, {53, "16:9"}, {120, "21:9"}},
                 [](const Settings &s) { return s.display.margin_columns; },
                 [](Settings &s, int value) { s.display.margin_columns = value; }),
             rows.toggle(
                 {"display.hud_at_edges", "HUD at the screen edges",
                  "Moves the health panel and the compass out to the edges of the "
                  "wide picture."},
                 [](Settings &s) -> bool & { return s.display.hud_at_edges; }, needs_wide_picture),
             rows.toggle({"display.downsample", "Downsample to 240 lines",
                          "Renders at the chosen resolution, then averages it back "
                          "to the original 240 lines: smooth edges "
                          "that keep the PSX's pixels."},
                         [](Settings &s) -> bool & { return s.display.downsample; }),
             rows.toggle({"display.crt", "CRT shader", "The picture as an old television shows it."},
                         [](Settings &s) -> bool & { return s.display.crt; }),
             rows.choice(
                 {"display.frame_rate", "Frame rate",
                  "Picture only: the game's own speed does not change with this. "
                  "Smooths the camera, your movement "
                  "and everything that moves; 15 is the game's own, with nothing "
                  "drawn between."},
                 {{DisplayOptions::original_frame_rate, "15 (original)"},
                  {30, "30 fps"},
                  {60, "60 fps"},
                  {72, "72 fps"},
                  {75, "75 fps"},
                  {90, "90 fps"},
                  {100, "100 fps"},
                  {120, "120 fps"},
                  {144, "144 fps"},
                  {165, "165 fps"},
                  {180, "180 fps"},
                  {240, "240 fps"},
                  {360, "360 fps"},
                  {DisplayOptions::uncapped_frame_rate, "Unlimited"}},
                 [](const Settings &s) { return s.display.frame_rate; },
                 [](Settings &s, int value) { s.display.frame_rate = value; })}};
}

OptionSection enhancements_section(const RowMaker &rows) {
    return {"Enhancements",
            {rows.toggle({"graphics.perspective", "Perspective-correct textures",
                          "Stops textures swimming on floors, walls and stairs."},
                         [](Settings &s) -> bool & { return s.graphics.perspective; }),
             rows.toggle({"graphics.subpixel", "Sub-pixel corners",
                          "Corners keep their fractions of a pixel: models do not "
                          "wobble, and small pieces of them do not "
                          "vanish."},
                         [](Settings &s) -> bool & { return s.graphics.subpixel; }),
             rows.toggle(
                 {"graphics.depth_buffer", "Z-buffer",
                  "What is nearer covers what is further at every pixel, instead of "
                  "whole faces drawn in order."},
                 [](Settings &s) -> bool & { return s.graphics.depth_buffer; }, needs_perspective),
             rows.choice({"display.true_color", "Shading", "Crosshatch, plain or smooth gradients."},
                         {{0, "Dither (original)"}, {1, "None"}, {2, "Smooth (24-bit)"}}, shading, set_shading),
             rows.choice(
                 {"graphics.ambient_occlusion", "SSAO", "Shades corners. Lower is cheaper."},
                 {{0, "Off"}, {1, "Low"}, {2, "Medium"}, {3, "High"}},
                 [](const Settings &s) { return static_cast<int>(s.graphics.ambient_occlusion); },
                 [](Settings &s, int value) { s.graphics.ambient_occlusion = static_cast<AmbientOcclusion>(value); }),
             rows.choice({"graphics.anisotropy", "Texture filtering", "Steadies textures seen at a glancing angle."},
                         {{0, "Off"}, {1, "Trilinear"}, {2, "2x"}, {4, "4x"}, {8, "8x"}, {16, "16x"}}, texture_filter,
                         set_texture_filter),
             rows.toggle({"graphics.pixel_lighting", "Per-pixel lighting",
                          "Lights and darkens surfaces at every pixel instead of blending "
                          "between their corners."},
                         [](Settings &s) -> bool & { return s.graphics.pixel_lighting; }),
             rows.toggle({"graphics.even_fog", "Even fog and lighting",
                          "Smooths out sudden jumps in fog and lighting between "
                          "floor tiles."},
                         [](Settings &s) -> bool & { return s.graphics.even_fog; }),
             rows.choice(
                 {"graphics.fog", "Fog",
                  "At the edges of a wide picture the game fogs a wall as if it were "
                  "nearer than it is, so the fog "
                  "shifts as you turn. By distance from the eye keeps it still."},
                 {{0, "At the corners (the game's)"}, {1, "By pixel depth"}, {2, "By distance from the eye"}},
                 [](const Settings &s) { return static_cast<int>(s.graphics.fog); },
                 [](Settings &s, int value) { s.graphics.fog = static_cast<FogMeasure>(value); }),
             rows.toggle(
                 {"graphics.glowing_spells", "Glowing spells",
                  "Magic projectiles light the walls, floor and creatures around "
                  "them in their own colour."},
                 [](Settings &s) -> bool & { return s.graphics.glowing_spells; }, needs_pixel_lighting)}};
}

OptionSection water_section(const RowMaker &rows) {
    return {
        "Water",
        {rows.toggle({"graphics.reflections", "Planar reflections",
                      "Still water mirrors the world. Costs a second view of it."},
                     [](Settings &s) -> bool & { return s.graphics.reflections; }),
         rows.toggle({"graphics.murk", "Murky water", "The deeper the water, the less is seen through it."},
                     [](Settings &s) -> bool & { return s.graphics.murk; }),
         rows.toggle({"graphics.waves", "Water waves", "The water swells, and ripples where something moves in it."},
                     [](Settings &s) -> bool & { return s.graphics.waves; })}};
}

OptionSection text_section(const RowMaker &rows, const std::shared_ptr<const SettingsAccess> &access) {
    constexpr Condition modern{[](const Settings &s) { return modern_lettering(s.text); }, "Needs the Modern font."};
    constexpr Condition original{[](const Settings &s) { return s.text.language != TextLanguage::retranslation; },
                                 "The Retranslation is always in the Modern font."};
    constexpr Condition retranslated{[](const Settings &s) { return s.text.language == TextLanguage::retranslation; },
                                     "Needs the Retranslation, the Language on the Gameplay page."};
    return {"Text",
            {rows.choice({"text.font", "Font",
                          "Modern: the port's lettering, with lower case, even spacing and redrawn signs and "
                          "dialogue. Classic: the game's own letters."},
                         {{0, "Classic"}, {1, "Modern"}},
                         [](const Settings &s) { return modern_lettering(s.text) ? 1 : 0; },
                         [](Settings &s, int value) { s.text.font = value != 0 ? TextFont::modern : TextFont::classic; },
                         original),
             rows.toggle({"text.pictures", "Signs and dialogue in the new fonts",
                          "Signs, dialogue, descriptions and place cards redrawn. Off shows the disc's own."},
                         [](Settings &s) -> bool & { return s.text.pictures; }, modern),
             rows.toggle({"text.normal_case", "Normal capitalisation",
                          "Menus, names and messages as Use Item, Short Sword, Level up. Off keeps the game's capitals."},
                         [](Settings &s) -> bool & { return s.text.normal_case; }, modern),
             rows.toggle({"text.proportional_pictures", "Proportional spacing in signs and dialogue",
                          "Letters placed by their shape and lines wrapped by their width. Applies to the next sign shown."},
                         [](Settings &s) -> bool & { return s.text.proportional_pictures; }, modern),
             rows.toggle({"text.proportional_menus", "Proportional spacing in menus",
                          "The same for menu labels. Numbers stay in their columns."},
                         [](Settings &s) -> bool & { return s.text.proportional_menus; }, modern),
             rows.toggle({"text.shadow_pictures", "Shadow under signs and dialogue",
                          "A dark shadow a pixel down and right of the letters, fading with them."},
                         [](Settings &s) -> bool & { return s.text.shadow_pictures; }, modern),
             rows.toggle({"text.shadow_menus", "Shadow under menu text",
                          "The same for menu labels, numbers and the short messages in play."},
                         [](Settings &s) -> bool & { return s.text.shadow_menus; }, modern),
             rows.toggle({"text.retranslated_pictures", "Retranslated signs and dialogue",
                          "The Retranslation's signs, dialogue, descriptions and place cards."},
                         [](Settings &s) -> bool & { return s.text.retranslated_pictures; }, retranslated),
             rows.toggle({"text.retranslated_labels", "Retranslated menus and names",
                          "The Retranslation's menu labels, item names and short messages."},
                         [](Settings &s) -> bool & { return s.text.retranslated_labels; }, retranslated),
             rows.action({"text.import_workbook", "Import the Retranslation's workbook",
                          "For translators: the Mod EN column of KF2_retranslation.ods, in the retranslation folder "
                          "beside the settings, in place of the built-in words. Save the workbook first."},
                         [access] { access->import_workbook(); }),
             rows.toggle({"text.workbook_at_start", "Read the workbook at start",
                          "Off: the built-in words are used until you import it."},
                         [](Settings &s) -> bool & { return s.text.workbook_at_start; }, retranslated),
             rows.action({"text.forget_workbook", "Use the built-in Retranslation",
                          "Until the workbook is read again."},
                         [access] { access->forget_workbook(); }),
             rows.action({"text.restore_fonts", "Restore the port's fonts",
                          "The Modern font's letters are pictures in the fonts folder beside the settings, for you to "
                          "redraw. This writes the port's own over them, your changes included."},
                         [access] { access->restore_fonts(); }),
             rows.action({"text.rebuild_fonts", "Rebuild the fonts from the disc",
                          "Writes the game's original letters, cut from your disc, over the fonts folder's, your changes "
                          "included."},
                         [access] { access->rebuild_fonts(); })}};
}

OptionSection experimental_section(const RowMaker &rows) {
    OptionRow render =
        rows.number({"graphics.render_distance", "Render distance",
                     "How far ahead the map is drawn, in floor tiles. The game stops at "
                     "10.5; past it the map is drawn further, up to 15, "
                     "and the reflections see it too. The game's fog is unchanged, so in a "
                     "fogged area what is added is drawn in the "
                     "dark."},
                    [](Settings &s) -> float & { return s.graphics.render_distance; }, {10.5, 15, 0.5, "%.1f"});
    render.describe = [](const OptionValue &value) {
        return std::get<double>(value) <= 10.5 ? std::string("The game's") : std::string();
    };
    OptionRow enhancement =
        rows.number({"graphics.enhancement_distance", "Enhancement distance",
                     "How far from the camera the enhancements reach, in floor tiles. Past "
                     "it a surface is drawn the game's own way: no "
                     "per-pixel lighting, texture filtering, ripples, ambient occlusion or "
                     "reflections."},
                    [](Settings &s) -> float & { return s.graphics.enhancement_distance; }, {0, 16, 0.5, "%.1f"});
    enhancement.describe = [](const OptionValue &value) {
        return std::get<double>(value) <= 0 ? std::string("Everywhere") : std::string();
    };
    return {"Experimental", {std::move(render), std::move(enhancement)}};
}

OptionPage audio_page(const RowMaker &rows) {
    return {"Audio",
            {{"Volume",
              {rows.number({"sound.volume", "Master", "Everything's level. Heard once the game goes on."},
                           [](Settings &s) -> float & { return s.sound.volume; }, {0, 1, 0.05, "%.2f"}),
               rows.number({"sound.game_volume", "Game", "Sound effects and the music in play."},
                           [](Settings &s) -> float & { return s.sound.game_volume; }, {0, 1, 0.05, "%.2f"}),
               rows.number({"sound.movie_volume", "Movies", "The sound streamed off the disc."},
                           [](Settings &s) -> float & { return s.sound.movie_volume; }, {0, 1, 0.05, "%.2f"}),
               rows.toggle({"sound.muted", "Mute", "No sound at all, whatever the volumes say."},
                           [](Settings &s) -> bool & { return s.sound.muted; })}},
             {"Quality",
              {rows.choice(
                   {"sound.interpolation", "Interpolation",
                    "How music and sound effects are resampled: the console's soft "
                    "filter, or sharper and brighter."},
                   {{0, "Gaussian (original)"}, {1, "Cubic"}, {2, "Sinc"}},
                   [](const Settings &s) { return static_cast<int>(s.sound.interpolation); },
                   [](Settings &s, int value) { s.sound.interpolation = static_cast<Interpolation>(value); }),
               rows.choice(
                   {"sound.reverb", "Reverb",
                    "The console's reverb, or a denser, smoother one sized from the "
                    "same room settings."},
                   {{static_cast<int>(ReverbMode::hardware), "Original"},
                    {static_cast<int>(ReverbMode::enhanced), "Enhanced"},
                    {static_cast<int>(ReverbMode::legacy), "Original, unfiltered"}},
                   [](const Settings &s) { return static_cast<int>(s.sound.reverb); },
                   [](Settings &s, int value) { s.sound.reverb = static_cast<ReverbMode>(value); }),
               rows.choice(
                   {"sound.positional", "Positional audio",
                    "Sound effects stay where they come from as you move and turn. "
                    "Headphones adds front and back."},
                   {{0, "Original"}, {1, "Speakers"}, {2, "Headphones"}},
                   [](const Settings &s) { return static_cast<int>(s.sound.positional); },
                   [](Settings &s, int value) { s.sound.positional = static_cast<PositionalMode>(value); })}}}};
}

OptionPage keyboard_page(const RowMaker &rows) {
    OptionSection controls{"Pad buttons", rows.bindings(BindingList::keys)};
    for (OptionRow &row : rows.bindings(BindingList::map_key))
        controls.rows.push_back(std::move(row));
    controls.rows.push_back(rows.change({"reset.keys", "Reset to defaults",
                                         "W A S D walk and strafe, the arrows walk and turn, Space "
                                         "and the left button "
                                         "attack, F and the middle button use, Q and the right "
                                         "button cast, Tab and Escape "
                                         "open the menu."},
                                        [](Settings &s) {
                                            reset_bindings(s, BindingList::keys);
                                            reset_bindings(s, BindingList::map_key);
                                        }));
    OptionSection shortcuts{"Shortcuts", rows.bindings(BindingList::shortcuts)};
    shortcuts.rows.push_back(rows.change({"reset.shortcut_keys", "Reset to defaults",
                                          "1 or R swaps the weapon, 2 or T the spell, 3 and 4 step through the "
                                          "hotkeys and "
                                          "Backspace uses one."},
                                         [](Settings &s) { reset_bindings(s, BindingList::shortcuts); }));
    return {"Keyboard and mouse",
            {{"Mouse look",
              {rows.number(
                   {"controls.mouse.turn_per_pixel", "Turn sensitivity",
                    "At 1.0 a quarter turn takes about 680 pixels of movement."},
                   [](Settings &s) -> float & { return s.mouse.turn_per_pixel; }, {0.1, 5, 0.05, "%.2f"}, {},
                   MouseLookOptions{}.turn_per_pixel),
               rows.number(
                   {"controls.mouse.pitch_per_pixel", "Look sensitivity", "The same, up and down."},
                   [](Settings &s) -> float & { return s.mouse.pitch_per_pixel; }, {0.1, 5, 0.05, "%.2f"}, {},
                   MouseLookOptions{}.pitch_per_pixel),
               rows.toggle({"controls.mouse.invert_pitch", "Invert look Y", "Push the mouse away to look down."},
                           [](Settings &s) -> bool & { return s.mouse.invert_pitch; }),
               rows.choice({"controls.mouse.capture_key", "Capture key",
                            "Lets the pointer go while you walk, and takes it back; a click on the picture takes it "
                            "back too. The key then does nothing else in play: Escape and Tab no longer open the "
                            "game's menu from there."},
                           {{0, "None"}, {1, "Escape"}, {2, "Tab"}, {3, "`"}, {4, "F9"}, {5, "F10"}, {6, "F12"}},
                           [](const Settings &s) { return static_cast<int>(s.mouse.capture_key); },
                           [](Settings &s, int value) { s.mouse.capture_key = static_cast<CaptureKey>(value); })}},
             std::move(controls),
             std::move(shortcuts)}};
}

OptionSection stick_section(const RowMaker &rows) {
    return {
        "Analog sticks",
        {rows.toggle({"controls.analog.look", "Right stick turns and looks",
                      "Off, the right stick does nothing while you walk; L2, R2 and the D-pad still look and turn."},
                     [](Settings &s) -> bool & { return s.analog.look; }, needs_right_stick),
         rows.toggle({"controls.analog.move", "Left stick walks",
                      "And strafes, or in 3D turns. Off, it is the D-pad again, all or nothing."},
                     [](Settings &s) -> bool & { return s.analog.move; }),
         rows.number({"controls.analog.turn_sensitivity", "Turn sensitivity",
                      "1.0 is the original's speed: a full push turns as fast as the "
                      "D-pad does. Past 1.0 the camera "
                      "turns faster than the game ever let it, which changes how its "
                      "fights play. In 3D it is the left "
                      "stick's turn."},
                     [](Settings &s) -> float & { return s.analog.turn_sensitivity; }, {0.1, 3, 0.05, "%.2f"}),
         rows.number(
             {"controls.analog.pitch_sensitivity", "Look sensitivity",
              "1.0 looks up and down as fast as L2 and R2 do. Past it is faster "
              "than the original."},
             [](Settings &s) -> float & { return s.analog.pitch_sensitivity; }, {0.1, 3, 0.05, "%.2f"},
             needs_right_stick),
         rows.number({"controls.analog.move_sensitivity", "Move sensitivity",
                      "Walking is the game's own speed at full deflection. Above 1.0 "
                      "would ask for a walk faster than it "
                      "has an animation for."},
                     [](Settings &s) -> float & { return s.analog.move_sensitivity; }, {0.1, 1.5, 0.05, "%.2f"}),
         rows.number(
             {"controls.analog.look_deadzone", "Look deadzone",
              "How far the stick must move before anything happens. Set it just "
              "past where the stick rests with "
              "your hands off the pad."},
             [](Settings &s) -> float & { return s.analog.look_deadzone; }, {0, 0.5, 0.01, "%.2f"}, needs_right_stick),
         rows.number(
             {"controls.analog.move_deadzone", "Move deadzone", "The same, for the left stick."},
             [](Settings &s) -> float & { return s.analog.move_deadzone; }, {0, 0.5, 0.01, "%.2f"}, needs_right_stick),
         rows.number(
             {"controls.analog.look_curve", "Look curve",
              "1.0 is linear. Higher gives finer aim near centre and the same "
              "speed at the edge, at the cost of "
              "a slower response in between."},
             [](Settings &s) -> float & { return s.analog.look_curve; }, {1, 3, 0.05, "%.2f"}, needs_right_stick),
         rows.number({"controls.analog.move_curve", "Move curve", "The same, for the left stick."},
                     [](Settings &s) -> float & { return s.analog.move_curve; }, {1, 3, 0.05, "%.2f"}),
         rows.toggle(
             {"controls.analog.look_acceleration", "Look acceleration",
              "Holding the stick out keeps speeding the camera up for the first "
              "half second, the way a modern "
              "shooter's does. Fine aim near centre is unaffected."},
             [](Settings &s) -> bool & { return s.analog.look_acceleration; }, needs_right_stick),
         rows.number(
             {"controls.analog.look_acceleration_max", "Acceleration x", "Times the stick's own speed."},
             [](Settings &s) -> float & { return s.analog.look_acceleration_max; }, {1, 4, 0.1, "%.1f"},
             needs_acceleration),
         rows.number(
             {"controls.analog.look_acceleration_s", "Acceleration time (s)", "How long it takes to get there."},
             [](Settings &s) -> float & { return s.analog.look_acceleration_s; }, {0.1, 2, 0.1, "%.1f"},
             needs_acceleration),
         rows.toggle({"controls.analog.look_ease", "Stick eases in and out",
                      "Off, the view turns at the stick's speed at once and stops when you let go. On, it takes a moment "
                      "to reach full speed and to stop, as it does on the D-pad. The top speed is the same."},
                     [](Settings &s) -> bool & { return s.analog.look_ease; }, needs_right_stick),
         rows.toggle({"controls.analog.look_stops", "Camera stops on release",
                      "With the easing, the view still stops at once when you let go."},
                     [](Settings &s) -> bool & { return s.analog.look_stops; }, needs_look_ease),
         rows.toggle(
             {"controls.analog.invert_pitch", "Invert look Y",
              "Reverses the right stick's up and down, like a plane's flight "
              "stick: push up to look down, pull "
              "back to look up."},
             [](Settings &s) -> bool & { return s.analog.invert_pitch; }, needs_right_stick),
         rows.toggle({"controls.analog.invert_turn", "Invert turn", "Push left to turn right."},
                     [](Settings &s) -> bool & { return s.analog.invert_turn; }),
         rows.toggle({"controls.analog.invert_strafe", "Invert strafe", "Push left to step right."},
                     [](Settings &s) -> bool & { return s.analog.invert_strafe; }, needs_right_stick),
         rows.toggle({"controls.analog.invert_forward", "Invert forward", "Pull back to walk forward."},
                     [](Settings &s) -> bool & { return s.analog.invert_forward; })}};
}

// The buttons the game reads nothing from, and Select. The touchpad opens the game's own map.
constexpr std::array<const char *, 4> map_buttons = {"leftstick", "rightstick", "back", ""};
OptionRow map_button(const RowMaker &rows) {
    return rows.choice({"map.pad_button", "Open the full-screen map with",
                        "The pad button that opens the map. G on the keyboard always does too."},
                       {{0, "L3 (left stick click)"}, {1, "R3 (right stick click)"}, {2, "Select / Back"}, {3, "None"}},
                       [](const Settings &s) {
                           const auto found = std::ranges::find(map_buttons, s.map.pad_button);
                           return static_cast<int>(std::min<std::ptrdiff_t>(found - map_buttons.begin(), 3));
                       },
                       [](Settings &s, int value) { s.map.pad_button = map_buttons.at(static_cast<std::size_t>(value)); },
                       {[](const Settings &s) { return s.map.enabled; }, "Needs the Map, on the Gameplay page."});
}

// By model, so it is the same one at the next start; one that is unplugged keeps its place.
OptionRow gamepad_choice(const std::shared_ptr<const SettingsAccess> &access) {
    OptionRow row;
    row.id = "controls.gamepad";
    row.kind = OptionKind::Choice;
    row.label = "Gamepad";
    row.help = "The one you play with, when several are plugged in. Automatic takes the first found. With one chosen, "
               "the others do nothing.";
    row.choices = {{OptionValue(std::string()), "Automatic"}};
    const auto listed = [&row](const std::string &model) {
        return std::ranges::find(row.choices, OptionValue(model), &verdite::OptionChoice::value) != row.choices.end();
    };
    for (const GamepadDevice &pad : access->gamepads)
        if (!listed(pad.model))
            row.choices.push_back({OptionValue(pad.model), pad.name});
    if (const std::string &chosen = access->now().gamepad; !listed(chosen))
        row.choices.push_back({OptionValue(chosen), "Not connected"});
    row.get = [access] { return OptionValue(access->now().gamepad); };
    row.set = [access](const OptionValue &value) {
        access->change([model = std::get<std::string>(value)](Settings &s) { s.gamepad = model; });
    };
    return row;
}

OptionPage gamepad_page(const RowMaker &rows, const std::shared_ptr<const SettingsAccess> &access) {
    OptionSection controls{"Pad buttons", rows.bindings(BindingList::buttons)};
    controls.rows.push_back(rows.change({"reset.buttons", "Reset to defaults", "A PlayStation pad's layout."},
                                        [](Settings &s) { reset_bindings(s, BindingList::buttons); }));
    return {"Gamepad",
            {{"",
              {gamepad_choice(access),
               rows.choice(
                   {"controls.analog.sticks", "Controls",
                    "2D: the left stick walks and strafes, the right stick turns and "
                    "looks. 3D: one stick, as tank "
                    "controls. The left stick walks forward and back and turns; L1 "
                    "and R1 strafe, L2 and R2 look up "
                    "and down, and the right stick is not used."},
                   {{0, "2D (twin sticks)"}, {1, "3D (one stick)"}},
                   [](const Settings &s) { return s.analog.mode == StickMode::tank ? 1 : 0; },
                   [](Settings &s, int value) { s.analog.mode = value == 1 ? StickMode::tank : StickMode::twin; }),
               rows.toggle({"controls.rumble", "Rumble", "The pad rumbles as you draw a bow and let the arrow fly."},
                           [](Settings &s) -> bool & { return s.bow_rumble.enabled; }),
               rows.toggle({"controls.rumble_hd", "HD rumble",
                            "Finer rumble on a Switch Pro Controller or a single Joy-Con, and on a DualSense plugged in "
                            "by USB. Other pads use their two motors."},
                           [](Settings &s) -> bool & { return s.bow_rumble.detailed; },
                           {[](const Settings &s) { return s.bow_rumble.enabled; }, "Needs Rumble."}),
               map_button(rows),
               rows.toggle({"controls.gyro_aim", "Gyro aims a drawn bow",
                            "While a bow or the arbalest is drawn, turn and tip the "
                            "pad to aim. Needs a pad with a gyroscope, "
                            "such as a DualShock 4, DualSense or Switch Pro."},
                           [](Settings &s) -> bool & { return s.mouse.gyro_aim; })}},
             std::move(controls),
             stick_section(rows)}};
}

OptionSection save_states_section(const RowMaker &rows, const std::shared_ptr<const SettingsAccess> &access) {
    OptionRow slot = rows.choice(
        {"gameplay.state_slot", "Slot",
         "The slot F2 saves to and F4 loads. The game's own saves are separate "
         "and not touched."},
        {}, [](const Settings &s) { return s.save_states.slot; },
        [](Settings &s, int value) { s.save_states.slot = value; });
    for (std::size_t i = 0; i < access->slots.size(); ++i)
        slot.choices.push_back({OptionValue(static_cast<double>(i)), std::to_string(i) + ": " + access->slots[i]});
    OptionSection section{
        "Save states",
        {std::move(slot),
         rows.action({"state.save", "Save", "Not while a menu, sign or conversation of the game's is open."},
                     [access] { access->save_state(); }),
         rows.action({"state.load", "Load", "The chosen slot. Closes this window."}, [access] {
             access->load_state({verdite::StatePlace::Kind::slot, access->now().save_states.slot});
         })}};
    for (const SavedStateChoice &saved : access->earlier) {
        OptionRow row = rows.action({"", "",
                                     "Kept by themselves as you save: the newest few, some from the last "
                                     "hour of play "
                                     "and the last in each recent area. Confirm loads it."},
                                    [access, place = saved.place] { access->load_state(place); });
        row.id = "state.earlier." + std::to_string(saved.place.number);
        row.label = "Earlier save: " + saved.holds;
        section.rows.push_back(std::move(row));
    }
    return section;
}

OptionSection play_section(const RowMaker &rows) {
    OptionRow turn = rows.number({"gameplay.enemy_turn", "Enemy turn speed",
                                  "How fast enemies turn to follow you, as a multiple of the game's own "
                                  "speed. Higher makes "
                                  "them harder to circle around."},
                                 [](Settings &s) -> float & { return s.enemy_turn.multiplier; }, {1, 8, 0.25, "x%.2f"});
    turn.describe = [](const OptionValue &value) {
        return std::get<double>(value) <= 1 ? std::string("x1 (original)") : std::string();
    };
    return {"Play",
            {rows.toggle({"gameplay.pause_in_background", "Pause in the background",
                          "The game stops and goes quiet while its window is not the "
                          "one in front."},
                         [](Settings &s) -> bool & { return s.pause_in_background; }),
             rows.toggle({"gameplay.reload_on_death", "Reload the last save on death",
                          "Puts you back at your last save instead of the menus."},
                         [](Settings &s) -> bool & { return s.death_reload.enabled; }),
             rows.choice({"gameplay.reload_slot", "Save slot to reload",
                          "Which save a death goes back to. \"Last used\" follows where you saved, save states "
                          "included."},
                         {{0, "Last used"}, {1, "Slot 1"}, {2, "Slot 2"}, {3, "Slot 3"}},
                         [](const Settings &s) { return s.death_reload.slot; },
                         [](Settings &s, int value) { s.death_reload.slot = value; }, needs_reload),
             rows.choice({"text.language", "Language",
                          "The game's own English; the Retranslation, a new English translation made from the "
                          "Japanese release, by PerdueEgg; or Japanese, text, menus and movies, from your own "
                          "Japanese King's Field II disc (SLPS-00069 or SLPS-91003) in the US disc's folder or "
                          "its \"japanese\" folder. Japanese is read when the game starts."},
                         {{0, "English"}, {1, "Retranslation"}, {2, "Japanese (next start)"}},
                         [](const Settings &s) { return static_cast<int>(s.text.language); },
                         [](Settings &s, int value) { s.text.language = static_cast<TextLanguage>(value); }),
             rows.choice({"map.enabled", "Map",
                          "A map of the area you are in: the whole floor plan, or only what you "
                          "have seen. G opens it, and the world stops while it is up; N shows a "
                          "small one in the corner."},
                         {{0, "Off"}, {1, "Whole area"}, {2, "Fill in as you go"}},
                         [](const Settings &s) { return !s.map.enabled ? 0 : s.map.fill_in ? 2 : 1; },
                         [](Settings &s, int value) {
                             s.map.enabled = value != 0;
                             if (value != 0)
                                 s.map.fill_in = value == 2;
                         }),
             rows.toggle({"gameplay.gear_compare", "Compare gear",
                          "Choosing equipment or browsing a shop shows every stat the item "
                          "would change, now and after."},
                         [](Settings &s) -> bool & { return s.gear_compare.enabled; }),
             rows.toggle({"gameplay.cursor_memory", "Cursor memory",
                          "The Items and Magic pages open on what you last highlighted, and "
                          "the equipment menus on what is "
                          "equipped."},
                         [](Settings &s) -> bool & { return s.cursor_memory.enabled; }),
             rows.toggle({"gameplay.cursor_items", "Remember the cursor on the Items page",
                          "The Items page opens on the item you last had highlighted."},
                         [](Settings &s) -> bool & { return s.cursor_memory.items; }, needs_cursor_memory),
             rows.toggle({"gameplay.cursor_magic", "Remember the cursor on the Magic page",
                          "The Magic page opens on the spell you last had highlighted."},
                         [](Settings &s) -> bool & { return s.cursor_memory.magic; }, needs_cursor_memory),
             rows.toggle({"gameplay.cursor_equipped", "Equipment sub menus open on what is equipped",
                          "Weapon, armour, accessories, attack magic and the second slot open on what is equipped."},
                         [](Settings &s) -> bool & { return s.cursor_memory.equipped; }, needs_cursor_memory),
             rows.toggle({"gameplay.npc_dialogue", "NPC dialogue",
                          "While an NPC's line is up, Interact goes straight to their next "
                          "line and Cancel ends the "
                          "conversation."},
                         [](Settings &s) -> bool & { return s.conversation.enabled; }),
             rows.toggle({"gameplay.dialogue_keep_pose", "No animations between lines",
                          "The NPC stays in their talking pose until the conversation ends. Off: every line plays "
                          "both animations."},
                         [](Settings &s) -> bool & { return s.conversation.keep_pose; }, needs_dialogue),
             rows.toggle({"gameplay.dialogue_guard_menu", "Cancel does not open the menu",
                          "Cancel is also the menu button, so ending a conversation with it would open the menu a "
                          "moment later."},
                         [](Settings &s) -> bool & { return s.conversation.guard_menu; }, needs_dialogue),
             rows.choice(
                 {"gameplay.message_fade", "Message fade length",
                  "How long signs and messages take to fade in and out. x1 is the "
                  "game's own speed."},
                 {{1, "x1 (original)"}, {2, "x2"}, {3, "x3"}, {4, "x4"}},
                 [](const Settings &s) { return s.conversation.fade_vblanks; },
                 [](Settings &s, int value) { s.conversation.fade_vblanks = value; }),
             rows.toggle({"controls.item_turn", "Turn a held item",
                          "When you pick up an item, move the mouse or push the right stick "
                          "to turn it; in the inventory and "
                          "the shops, push the right stick. It spins again when you let go."},
                         [](Settings &s) -> bool & { return s.item_turn.enabled; }),
             rows.toggle({"controls.item_turn_gyro", "Gyro turns it too",
                          "Turn and tip the pad and the item turns with it. Needs a "
                          "pad with a gyroscope."},
                         [](Settings &s) -> bool & { return s.item_turn.gyro; },
                         {[](const Settings &s) { return s.item_turn.enabled; }, "Needs Turn a held item."}),
             std::move(turn),
             rows.toggle(
                 {"gameplay.enemy_track", "Track you while standing",
                  "An enemy standing still keeps turning to face you, instead of "
                  "only between moves."},
                 [](Settings &s) -> bool & { return s.enemy_turn.track; },
                 {[](const Settings &s) { return s.enemy_turn.multiplier > 1; }, "Needs a faster Enemy turn speed."}),
             rows.toggle({"gameplay.hit_flash", "Enemies flash when hit",
                          "An enemy flushes red for a moment when it takes damage."},
                         [](Settings &s) -> bool & { return s.hit_flash.enabled; }),
             rows.toggle({"gameplay.gold_pickup", "Pick up gold automatically",
                          "Gold within reach goes straight into your purse. You still open "
                          "chests yourself."},
                         [](Settings &s) -> bool & { return s.gold_pickup.enabled; })}};
}

OptionSection shortcuts_section(const RowMaker &rows) {
    return {"Shortcuts",
            {rows.toggle({"gameplay.shortcuts", "Shortcuts",
                          "Souls-style hands and hotkeys: two weapons in the right "
                          "hand, two attack spells in the left, five "
                          "hotkeys, swapped with the d-pad. To assign: in Equipment, "
                          "a weapon or an attack spell asks which "
                          "of its hand's two slots it goes in; the Hotkeys row asks "
                          "which hotkey."},
                         [](Settings &s) -> bool & { return s.shortcuts.enabled; }),
             rows.choice(
                 {"gameplay.shortcuts_pad", "Controller buttons",
                  "Original: Square attacks, Triangle casts, Select uses the current "
                  "hotkey. Modern: R1 attacks, L1 "
                  "casts, Square uses the hotkey. Modern (triggers): R2 attacks, L2 "
                  "casts, R1 is the action button, "
                  "L1 uses the hotkey. In the modern layouts the sticks move and "
                  "look. In all three, d-pad Right and "
                  "Left swap the weapon and the spell, and Down and Up step through "
                  "the hotkeys."},
                 {{static_cast<int>(PadScheme::original), "Original"},
                  {static_cast<int>(PadScheme::modern), "Modern"},
                  {static_cast<int>(PadScheme::modern_triggers), "Modern (triggers)"}},
                 [](const Settings &s) { return static_cast<int>(s.shortcuts.pad); },
                 [](Settings &s, int value) { s.shortcuts.pad = static_cast<PadScheme>(value); }, needs_shortcuts),
             rows.choice(
                 {"gameplay.shortcuts_labels", "In-game labels",
                  "Keyboard keys also renames the Equipment page's Select button row "
                  "to Hotkeys."},
                 {{1, "Keyboard keys"}, {0, "Controller buttons"}},
                 [](const Settings &s) { return s.shortcuts.key_labels ? 1 : 0; },
                 [](Settings &s, int value) { s.shortcuts.key_labels = value == 1; }, needs_shortcuts),
             rows.toggle(
                 {"gameplay.shortcuts_fade", "Fade when idle",
                  "The hands and hotkey cards fade to a quarter of their opacity "
                  "after a few seconds without a "
                  "press, and come back at once on the next one."},
                 [](Settings &s) -> bool & { return s.shortcuts.fades; }, needs_shortcuts)}};
}
} // namespace

std::vector<OptionPage> settings_option_pages(SettingsAccess access) {
    const auto shared = std::make_shared<const SettingsAccess>(std::move(access));
    const RowMaker rows(shared);
    std::vector<OptionPage> pages;
    pages.push_back({"Gameplay", {play_section(rows), shortcuts_section(rows), save_states_section(rows, shared)}});
    pages.push_back(
        {"Video",
         {picture_section(rows), enhancements_section(rows), water_section(rows), text_section(rows, shared), experimental_section(rows)}});
    pages.push_back(audio_page(rows));
    pages.push_back(keyboard_page(rows));
    pages.push_back(gamepad_page(rows, shared));
    pages.push_back(interface_page(rows, shared));
    return pages;
}
} // namespace kf
