#include "setup_spec.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>

namespace kf {
namespace {
using verdite::OptionKind;
using verdite::OptionRow;
using verdite::OptionValue;
using verdite::SetupGroup;
using verdite::SetupOptionItem;
using verdite::SetupPage;
using verdite::SetupValue;
using Values = std::vector<SetupValue>;
using Tiers = std::vector<std::string>;

// The tiers' ids are main's.
const std::string original = "original", balanced = "original++", modern = "modern";

SetupValue on(std::string option) { return {std::move(option), true}; }
SetupValue off(std::string option) { return {std::move(option), false}; }
SetupValue number(std::string option, double value) { return {std::move(option), value}; }

// ---- The display, chosen by itself
// -------------------------------------------------------------------------------------
struct Display {
    int resolution_scale, margin_columns, frame_rate;
};
constexpr int console_lines = 240;

struct Shape {
    double aspect;
    int margin_columns;
    const char *name;
};
constexpr std::array<Shape, 4> shapes = {
    {{4.0 / 3, 0, "4:3"}, {16.0 / 10, 32, "16:10"}, {16.0 / 9, 53, "16:9"}, {64.0 / 27, 120, "21:9"}}};
constexpr std::array<int, 12> frame_rates = {15, 30, 60, 72, 75, 90, 100, 120, 144, 165, 180, 240};

Display display_as_set(const Settings &now) {
    return {now.display.resolution_scale, now.display.margin_columns, now.display.frame_rate};
}

// The monitor's shape, the most lines it holds whole, the rate nearest its own
// (as set, when it does not say).
Display display_for(const SetupMonitor &monitor, const Settings &now) {
    const double aspect = static_cast<double>(monitor.width_px) / monitor.height_px;
    const auto shape =
        std::ranges::min_element(shapes, {}, [&](const Shape &s) { return std::abs(s.aspect - aspect); });
    const auto rate = std::ranges::min_element(
        frame_rates, {}, [&](int hz) { return std::abs(static_cast<float>(hz) - monitor.refresh_hz); });
    return {std::clamp(monitor.height_px / console_lines, 1, 8), shape->margin_columns,
            monitor.refresh_hz > 0 ? *rate : now.display.frame_rate};
}

// Whether the player never chose how the picture is shown.
bool display_untouched(const Settings &now) {
    const Display set = display_as_set(now), fresh = display_as_set(Settings{});
    return set.resolution_scale == fresh.resolution_scale && set.margin_columns == fresh.margin_columns &&
           set.frame_rate == fresh.frame_rate;
}

Values display_values(const Display &display) {
    return {number("display.resolution_scale", display.resolution_scale),
            number("display.aspect", display.margin_columns), number("display.frame_rate", display.frame_rate)};
}

// "1440p / 16:9 / 60 fps"
std::string display_line(const Display &display) {
    const auto shape = std::ranges::find(shapes, display.margin_columns, &Shape::margin_columns);
    const std::string rate = display.frame_rate == DisplayOptions::uncapped_frame_rate
                                 ? "unlimited"
                                 : std::to_string(display.frame_rate) + " fps";
    return std::to_string(display.resolution_scale * console_lines) + "p / " +
           (shape != shapes.end() ? shape->name : "custom") + " / " + rate;
}

SetupPage display_page(const std::optional<SetupMonitor> &monitor) {
    std::string text = "How the picture is shown. These are asked on their own, apart from the styles that follow.";
    if (monitor)
        text += " Your display: " + std::to_string(monitor->width_px) + " x " + std::to_string(monitor->height_px) +
                (monitor->refresh_hz > 0 ? " at " + std::to_string(std::lround(monitor->refresh_hz)) + " Hz." : ".");
    return {"display",
            "Display",
            std::move(text),
            {SetupOptionItem{"display.fullscreen", {}}, SetupOptionItem{"display.resolution_scale", {}},
             SetupOptionItem{"display.aspect", {}},
             SetupOptionItem{"display.frame_rate", {}, verdite::SetupOptionLook::Slider}}};
}

// ---- The styles, a page for each category
// -----------------------------------------------------------------------------
constexpr const char *tiers_text = "Choose an option for each row, or set them all at once. Balanced keeps the "
                                   "PlayStation's look and feel and fixes what the hardware got wrong.";

SetupPage controls_page() {
    return {"controls",
            "Controls",
            tiers_text,
            {SetupGroup{"movement",
                        "Movement",
                        "",
                        {{"D-pad only",
                          "The D-pad only, as the PlayStation had. The analog sticks do nothing.",
                          {original},
                          {off("controls.analog.enabled")}},
                         {"Analog sticks",
                          "The analog sticks are on. How they turn you is chosen on the turning page.",
                          {balanced, modern},
                          {on("controls.analog.enabled")}}}},
             SetupGroup{"haptics",
                        "Rumble and gyro",
                        "",
                        {{"No rumble or gyro",
                          "No rumble and no gyro; the original release had neither.",
                          {original},
                          {off("controls.rumble"), off("controls.gyro_aim"), off("controls.item_turn_gyro")}},
                         {"Plain rumble",
                          "Plain rumble as a bow is drawn and loosed; no gyro.",
                          {balanced},
                          {on("controls.rumble"), off("controls.rumble_hd"), off("controls.gyro_aim"),
                           off("controls.item_turn_gyro")}},
                         {"HD rumble and gyro aim",
                          "HD rumble, and the pad's gyro aims a drawn bow and turns an item you are shown.",
                          {modern},
                          {on("controls.rumble"), on("controls.rumble_hd"), on("controls.gyro_aim"),
                           on("controls.item_turn_gyro")}}}},
             SetupGroup{"shortcuts",
                        "Hands and hotkeys",
                        "",
                        {{"Controls as released",
                          "The controls as released: one weapon, one attack spell, and the Select shortcut.",
                          {original, balanced},
                          {off("gameplay.shortcuts")}},
                         {"Two hands, five hotkeys",
                          "Two weapons and two attack spells in hand, and five hotkeys: the D-pad swaps hands and "
                          "cycles hotkeys, Select uses one. Assigned from the Equipment menu.",
                          {modern},
                          {on("gameplay.shortcuts")}}}}},
            verdite::SetupPageTiers::Offered};
}

SetupGroup image_group() {
    constexpr double dithered = 0, plain = 1, smooth = 2;
    const auto values = [](bool steady, double shading, double filter) -> Values {
        return {{"graphics.perspective", steady},
                {"graphics.subpixel", steady},
                {"graphics.depth_buffer", steady},
                number("display.true_color", shading),
                number("graphics.anisotropy", filter)};
    };
    return {"image",
            "Image",
            "",
            {{"Wobbling, warping, dithered",
              "As the PlayStation drew it: no perspective correction (textures warp), no sub-pixel precision "
              "(polygons wobble), no Z-buffer, dithered 15-bit colour, unfiltered textures.",
              {original},
              values(false, dithered, 0)},
             {"Steady, sharp pixels",
              "Perspective-correct textures, sub-pixel precision and a Z-buffer; no dither. Colour stays 15-bit and "
              "textures unfiltered.",
              {balanced},
              values(true, plain, 0)},
             {"Smooth and filtered",
              "Perspective-correct textures, sub-pixel precision, a Z-buffer and no dither, plus 24-bit colour, 16x "
              "anisotropic filtering and mipmaps.",
              {modern},
              values(true, smooth, 16),
              true}}};
}

SetupGroup lighting_group() {
    const auto values = [](bool smooth, FogMeasure fog, AmbientOcclusion shadows, bool spells) -> Values {
        return {{"graphics.pixel_lighting", smooth},
                {"graphics.even_fog", smooth},
                number("graphics.fog", static_cast<double>(fog)),
                number("graphics.ambient_occlusion", static_cast<double>(shadows)),
                {"graphics.glowing_spells", spells}};
    };
    return {"lighting",
            "Lighting and fog",
            "",
            {{"Corner lighting",
              "Light and fog worked out at each polygon's corners, as the console did. No ambient occlusion, no light "
              "from spells.",
              {original},
              values(false, FogMeasure::corners, AmbientOcclusion::off, false)},
             {"Smooth lighting and fog",
              "Per-pixel lighting, light and fog blended across tile edges, and fog by distance from the eye. No "
              "ambient occlusion, no light from spells.",
              {balanced},
              values(true, FogMeasure::distance, AmbientOcclusion::off, false)},
             {"Smooth, with soft shadows",
              "Per-pixel lighting, blended light and fog, and fog by distance from the eye, plus ambient occlusion "
              "(medium) and spells that light their surroundings.",
              {modern},
              values(true, FogMeasure::distance, AmbientOcclusion::medium, true),
              true}}};
}

SetupGroup water_group() {
    return {"water",
            "Water",
            "",
            {{"Flat water",
              "Flat water, as released: no waves, no reflections.",
              {original, balanced},
              {off("graphics.waves"), off("graphics.reflections")}},
             {"Waves and reflections",
              "Waves (a swell and ripples) and planar reflections of the world in the water.",
              {modern},
              {on("graphics.waves"), on("graphics.reflections")},
              true}}};
}

SetupGroup lettering_group() {
    return {"lettering",
            "Lettering",
            "",
            {{"Classic font",
              "The game's own capital letters, as the PlayStation drew them.",
              {original, balanced},
              {number("text.font", 0)}},
             {"Modern font",
              "New fonts with lower case and even spacing, and the signs and dialogue redrawn in them.",
              {modern},
              {number("text.font", 1)}}}};
}

SetupGroup sound_group() {
    const auto values = [](Interpolation interpolation, ReverbMode reverb, PositionalMode positional) -> Values {
        return {number("sound.interpolation", static_cast<double>(interpolation)),
                number("sound.reverb", static_cast<double>(reverb)),
                number("sound.positional", static_cast<double>(positional))};
    };
    return {"audio",
            "Sound",
            "",
            {{"Console sound",
              "The console's Gaussian interpolation and its reverb; no 3D positioning of sound effects.",
              {original},
              values(Interpolation::gaussian, ReverbMode::hardware, PositionalMode::original)},
             {"Sharper resampling",
              "Sinc interpolation (sharper); the console's reverb, and no 3D positioning.",
              {balanced},
              values(Interpolation::sinc, ReverbMode::hardware, PositionalMode::original)},
             {"3D sound and dense reverb",
              "Sinc interpolation, an enhanced reverb, and 3D positioned sound effects set for headphones.",
              {modern},
              values(Interpolation::sinc, ReverbMode::enhanced, PositionalMode::headphones)}}};
}

SetupGroup view_group() {
    return {"view",
            "View",
            "",
            {{"HUD in the middle",
              "The HUD in the middle of the picture, and the game's own view distance (10.5 tiles).",
              {original, balanced},
              {off("display.hud_at_edges"), number("graphics.render_distance", 10.5)}},
             {"Wide view and far draw",
              "The HUD at the edges of a wide picture, and the world drawn out to 15 tiles.",
              {modern},
              {on("display.hud_at_edges"), number("graphics.render_distance", 15)}}}};
}

SetupPage presentation_page() {
    return {"presentation",
            "Presentation",
            tiers_text,
            {image_group(), lettering_group(), lighting_group(), water_group(), sound_group(), view_group()},
            verdite::SetupPageTiers::Offered};
}

SetupPage gameplay_page() {
    return {"gameplay",
            "Gameplay",
            tiers_text,
            {SetupGroup{"gear",
                        "Comparing gear",
                        "",
                        {{"Prompts as released",
                          "The equip and buy prompts as released.",
                          {original},
                          {off("gameplay.gear_compare")}},
                         {"Full stat comparison",
                          "The equip and buy prompts show every stat the item would change, now and after.",
                          {balanced, modern},
                          {on("gameplay.gear_compare")}}}},
             SetupGroup{"menus",
                        "Menus and conversations",
                        "",
                        {{"As released",
                          "The menus and conversations as released.",
                          {original},
                          {off("gameplay.cursor_memory"), off("gameplay.npc_dialogue")}},
                         {"Menus remember",
                          "The Items and Magic pages open where you left them, and the equipment menus on what is "
                          "equipped.",
                          {balanced},
                          {on("gameplay.cursor_memory"), off("gameplay.npc_dialogue")}},
                         {"King's Field III's",
                          "Menus remember, and in a conversation Interact goes straight to the next line and Cancel "
                          "ends it, as in King's Field III.",
                          {modern},
                          {on("gameplay.cursor_memory"), on("gameplay.npc_dialogue")}}}},
             SetupGroup{"death",
                        "On death",
                        "",
                        {{"No auto reload",
                          "The game's own death, with no automatic reload.",
                          {original},
                          {off("gameplay.reload_on_death")}},
                         {"Reload last save",
                          "Your last save is reloaded two seconds after dying.",
                          {balanced, modern},
                          {on("gameplay.reload_on_death")}}}}},
            verdite::SetupPageTiers::Offered};
}

// ---- Turning: the one page with a trade-off to explain
// ----------------------------------------------------------------
SetupPage turning_page() {
    constexpr double twin = 0, tank = 1;
    return {"turning",
            "Turning and difficulty",
            "King's Field's fights are balanced around how fast you turn. On the PlayStation you turned at one fixed "
            "rate, and every creature was tuned to keep up with it.\n\n"
            "The port can turn you faster. Look acceleration on the right stick speeds the turn up to 2.2 times while "
            "you hold it out, and mouse look turns as fast as you move the mouse. A creature at its original pace can "
            "then be circled forever without landing a hit.\n\n"
            "The answer is to let creatures turn faster when they turn toward you; their wandering keeps the game's "
            "pace. Choose how you will control the game, and the enemy turn speed below follows it. You can set it "
            "yourself.",
            {SetupGroup{"turning",
                        "Controls",
                        "",
                        {{"Tank controls (3D)",
                          "One stick walks and turns, as the D-pad does; L1 and R1 strafe. You turn at the original "
                          "rate.",
                          {original, balanced},
                          {number("controls.analog.sticks", tank), off("controls.analog.look_acceleration")},
                          false,
                          {number("gameplay.enemy_turn", 1)}},
                         {"Twin stick (2D)",
                          "The left stick walks and strafes, the right stick turns and looks, at the D-pad's rate. You "
                          "turn at the original rate.",
                          {},
                          {number("controls.analog.sticks", twin), off("controls.analog.look_acceleration")},
                          false,
                          {number("gameplay.enemy_turn", 1)}},
                         {"Twin stick (2D) with acceleration",
                          "As twin stick, but holding the right stick out speeds the turn up to 2.2 times. Enemy turn "
                          "speed rises to x2.25 to match.",
                          {modern},
                          {number("controls.analog.sticks", twin), on("controls.analog.look_acceleration")},
                          false,
                          {number("gameplay.enemy_turn", 2.25)}}}},
             SetupOptionItem{"gameplay.enemy_turn", {}}},
            verdite::SetupPageTiers::Hidden,
            "gameplay"};
}

verdite::SetupWelcome welcome(SetupRun run) {
    const char *start = "Choose a starting point. Every choice it makes is shown on the pages that follow, where you "
                        "can change any of them.";
    if (run == SetupRun::again)
        return {"Run Setup Again",
                "Choose again how King's Field should look, sound and control. Your current settings are kept until "
                "you finish.",
                start, "Cancel"};
    return {"Welcome",
            "Before you play, choose how King's Field should look, sound and control. Everything here can be changed "
            "later: F1 opens the settings, and the setup can be run again from the game's menu (Circle or B on the "
            "pad, Tab on the keyboard): Port Settings, Display, Run Setup.",
            start, "Skip setup"};
}
} // namespace

verdite::SetupSpec setup_spec(const Settings &now, SetupRun run, const std::optional<SetupMonitor> &monitor) {
    const bool known = monitor && monitor->width_px > 0 && monitor->height_px > 0;
    const bool suggest = run == SetupRun::first && known && display_untouched(now);
    const Display start = suggest ? display_for(*monitor, now) : display_as_set(now);
    const Display console{1, 0, DisplayOptions::original_frame_rate};
    const Values starting = suggest ? display_values(start) : Values{};
    verdite::SetupSpec spec;
    spec.version = setup_version;
    spec.welcome = welcome(run);
    spec.tiers = {{original, "Original", "The game as the PlayStation ran it."},
                  {balanced, "Balanced", "That look and feel, with what the hardware got wrong fixed."},
                  {modern, "Modern", "The port's enhancements."}};
    spec.presets = {
        {modern, "Modern (recommended)",
         "Every enhancement the port adds: smoother frame rate, sharper textures and lighting, twin-stick controls, "
         "and better sound.",
         modern, starting, display_line(start)},
        {balanced, "Balanced",
         "The PlayStation's look and feel, with its rendering artifacts (texture warping, vertex jitter) corrected, "
         "analog controls and enhanced sound.",
         balanced, starting, display_line(start)},
        {original, "Original", "The game as the PlayStation ran it: its picture, D-pad controls and sound.", original,
         display_values(console), display_line(console)},
        {"custom", "Custom", "Start from your current settings.", "", starting, display_line(start)}};
    spec.pages = {display_page(known ? monitor : std::nullopt), controls_page(), presentation_page(), gameplay_page(),
                  turning_page()};
    return spec;
}

std::vector<verdite::OptionPage> setup_option_pages(SettingsAccess access) {
    const auto shared = std::make_shared<const SettingsAccess>(access);
    std::vector<verdite::OptionPage> pages = settings_option_pages(std::move(access));
    OptionRow sticks;
    sticks.id = "controls.analog.enabled";
    sticks.kind = OptionKind::Toggle;
    sticks.label = "Analog sticks";
    sticks.get = [shared] { return OptionValue(shared->now().analog.enabled); };
    sticks.set = [shared](const OptionValue &value) {
        shared->change([enabled = std::get<bool>(value)](Settings &s) { s.analog.enabled = enabled; });
    };
    pages.push_back({"Setup", {{"", {std::move(sticks)}}}});
    for (verdite::OptionPage &page : pages)
        for (verdite::OptionSection &section : page.sections)
            for (OptionRow &row : section.rows)
                row.state = nullptr;
    return pages;
}
} // namespace kf
