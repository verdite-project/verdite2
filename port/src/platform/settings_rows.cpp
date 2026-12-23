#include <kf/platform/settings_rows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace kf {
namespace {
constexpr double same_within = 1e-4;
bool same(double a, double b) { return std::fabs(a - b) < same_within; }

// At most two decimals, none that are zero: "1.25", "1.5", "2".
std::string number(double value) {
    std::array<char, 32> text{};
    std::snprintf(text.data(), text.size(), "%.2f", value);
    std::string trimmed = text.data();
    trimmed.erase(trimmed.find_last_not_of('0') + 1);
    if (trimmed.ends_with('.'))
        trimmed.pop_back();
    return trimmed;
}

template <std::size_t Count>
std::string named(const std::array<const char *, Count> &names, double value) {
    const auto at = static_cast<std::size_t>(std::max(0.0, std::round(value)));
    return at < Count && same(value, static_cast<double>(at)) ? names[at] : number(value);
}

// A row over two options the file set apart: between the first two steps, so
// Left and Right both leave it.
constexpr double custom_pair = 0.5;
// A sensitivity row's: below the first step.
constexpr double custom_sensitivity = -1;

constexpr std::array<double, 2> off_on = {0, 1};
constexpr double no_rumble = 0, motor_rumble = 1, hd_rumble = 2;
constexpr std::array<double, 3> rumbles = {no_rumble, motor_rumble, hd_rumble};
double rumble(const Settings &s) {
    return !s.bow_rumble.enabled ? no_rumble : s.bow_rumble.detailed ? hd_rumble : motor_rumble;
}
void set_rumble(Settings &s, double value) {
    s.bow_rumble.enabled = value != no_rumble;
    if (s.bow_rumble.enabled) // off keeps the choice
        s.bow_rumble.detailed = value == hd_rumble;
}
constexpr std::array<double, 4> shortcut_pads = {0, 1, 2, 3}; // off, then PadScheme's
double shortcut_pad(const Settings &s) { return s.shortcuts.enabled ? 1 + static_cast<double>(s.shortcuts.pad) : 0; }
void set_shortcut_pad(Settings &s, double value) {
    s.shortcuts.enabled = value > 0;
    if (value > 0) // off leaves the buttons kept
        s.shortcuts.pad = static_cast<PadScheme>(static_cast<int>(value) - 1);
}
std::string off_on_text(double value) { return same(value, custom_pair) ? "CUSTOM" : value != 0 ? "ON" : "OFF"; }

constexpr double windowed = 0, fullscreen = 1, borderless = 2;
constexpr std::array<double, 3> window_modes = {windowed, fullscreen, borderless};
double window_mode(const Settings &s) {
    if (!s.display.fullscreen)
        return windowed;
    return s.display.borderless ? borderless : fullscreen;
}
void set_window_mode(Settings &s, double mode) {
    s.display.fullscreen = mode != windowed;
    if (s.display.fullscreen) // windowed keeps how the screen was covered, for F11
        s.display.borderless = mode == borderless;
}

// ENHANCED is the surface, the waves and the murk; FULL adds the reflections, which cost a second view.
constexpr double original_water = 0, enhanced_water = 1, full_water = 2;
constexpr std::array<double, 3> waters = {original_water, enhanced_water, full_water};
double water_look(const Settings &s) {
    const GraphicsOptions &look = s.graphics;
    if (look.waves != look.murk || (look.reflections && !look.waves))
        return custom_pair;
    return look.reflections ? full_water : look.waves ? enhanced_water : original_water;
}
void set_water_look(Settings &s, double value) {
    s.graphics.waves = s.graphics.murk = value >= enhanced_water;
    s.graphics.reflections = value >= full_water;
}

constexpr std::array<double, 8> scales = {1, 2, 3, 4, 5, 6, 7, 8};
constexpr int console_lines = 240;

// The aspect as DisplayOptions keeps it, in columns a side.
constexpr std::array<double, 4> aspect_margins = {0, 32, 53, 120};
std::string aspect_text(double margin) {
    constexpr std::array<const char *, 4> names = {"4/3", "16/10", "16/9", "21/9"};
    for (std::size_t i = 0; i < names.size(); ++i)
        if (same(margin, aspect_margins[i]))
            return names[i];
    return number(margin);
}

// As main's row: its own rate, those of common displays, and none.
constexpr double uncapped_row = 1001; // after the highest rate
constexpr std::array<double, 14> frame_rates = {DisplayOptions::original_frame_rate, 30, 60, 72, 75, 90, 100, 120, 144, 165, 180, 240,
                                                360, uncapped_row};
std::string frame_rate_text(double value) {
    return value == DisplayOptions::original_frame_rate ? "ORIGINAL" : value == uncapped_row ? "UNCAPPED" : number(value);
}

constexpr std::array<double, 4> screen_filters = {0, 1, 2, 3};
constexpr std::array<double, 4> occlusions = {0, 1, 2, 3};
constexpr std::array<double, 3> fogs = {0, 1, 2};
constexpr double original_distance = 10.5, longest_distance = 15; // map cells
constexpr std::array<double, 2> render_distances = {original_distance, longest_distance};

// The anisotropic samples; 1: the mipmaps alone, 0: neither.
constexpr std::array<double, 6> texture_filters = {0, 1, 2, 4, 8, 16};
std::string texture_filter_text(double value) {
    return value <= 0 ? "OFF" : value == 1 ? "TRILINEAR" : number(value) + "X";
}

constexpr double dithered = 0, banded = 1, smooth = 2;
constexpr std::array<double, 3> shadings = {dithered, banded, smooth};
double shading(const Settings &s) { return s.display.true_color ? smooth : s.display.dither ? dithered : banded; }
void set_shading(Settings &s, double value) {
    s.display.true_color = value == smooth;
    s.display.dither = value == dithered;
}

constexpr std::array<double, 12> enemy_turns = {1, 1.25, 1.5, 1.75, 2, 2.25, 2.5, 3, 4, 5, 6, 8};

constexpr double twin = 0, twin_accelerated = 1, tank = 2;
constexpr std::array<double, 3> stick_modes = {twin, twin_accelerated, tank};
double stick_mode(const Settings &s) {
    if (s.analog.mode == StickMode::tank)
        return tank;
    return s.analog.look_acceleration ? twin_accelerated : twin;
}
void set_stick_mode(Settings &s, double mode) {
    s.analog.mode = mode == tank ? StickMode::tank : StickMode::twin;
    s.analog.look_acceleration = mode == twin_accelerated;
}

constexpr std::array<double, 9> stick_steps = {0.5, 0.75, 1, 1.25, 1.5, 1.75, 2, 2.5, 3};
constexpr std::array<double, 11> mouse_steps = {0.25, 0.5, 0.75, 1, 1.25, 1.5, 2, 2.5, 3, 4, 5};
std::string sensitivity_text(double value) { return value < 0 ? "CUSTOM" : "X" + number(value); }
double together(double turn, double look) { return same(turn, look) ? turn : custom_sensitivity; }
constexpr std::array<double, 3> positional_modes = {static_cast<double>(PositionalMode::original),
                                                   static_cast<double>(PositionalMode::speakers),
                                                   static_cast<double>(PositionalMode::headphones)};
// X1 for the mouse is the turn a pixel gives by default.
constexpr float mouse_unit = MouseLookOptions{}.turn_per_pixel;

// main's pages and rows (its patches/PortSettings.cs), those whose feature is here.
constexpr std::array<double, 3> languages = {0, 1, 2}; // TextLanguage

constexpr std::array rows = {
    SettingsRow{SettingsTopic::display, "DISPLAY", window_modes,
                [](double value) {
                    return named(std::array{"WINDOWED", "FULLSCREEN", "BORDERLESS"}, value);
                },
                window_mode, set_window_mode},
    SettingsRow{SettingsTopic::display, "RESOLUTION", scales,
                [](double value) { return number(value * console_lines) + "P"; },
                [](const Settings &s) -> double { return s.display.resolution_scale; },
                [](Settings &s, double value) { s.display.resolution_scale = static_cast<int>(value); }},
    SettingsRow{SettingsTopic::display, "SCREEN FILTER", screen_filters,
                [](double value) {
                    return named(std::array{"OFF", "DOWNSAMPLE", "CRT", "DOWNSAMPLE CRT"}, value);
                },
                [](const Settings &s) -> double { return (s.display.downsample ? 1 : 0) + (s.display.crt ? 2 : 0); },
                [](Settings &s, double value) {
                    s.display.downsample = value == 1 || value == 3;
                    s.display.crt = value >= 2;
                }},
    SettingsRow{SettingsTopic::display, "FRAME RATE", frame_rates, frame_rate_text,
                [](const Settings &s) -> double {
                    return s.display.frame_rate == DisplayOptions::uncapped_frame_rate ? uncapped_row : s.display.frame_rate;
                },
                [](Settings &s, double value) {
                    s.display.frame_rate = value == uncapped_row ? DisplayOptions::uncapped_frame_rate : static_cast<int>(value);
                }},
    SettingsRow{SettingsTopic::display, "ASPECT", aspect_margins, aspect_text,
                [](const Settings &s) -> double { return s.display.margin_columns; },
                [](Settings &s, double value) { s.display.margin_columns = static_cast<int>(value); }},
    SettingsRow{SettingsTopic::display, "HUD AT EDGES", off_on, off_on_text,
                [](const Settings &s) -> double { return s.display.hud_at_edges; },
                [](Settings &s, double value) { s.display.hud_at_edges = value != 0; },
                [](const Settings &s) { return s.display.margin_columns != 0; }},
    SettingsRow{SettingsTopic::display, "RUN SETUP", {}, nullptr, nullptr, nullptr, nullptr, "setup"},

    SettingsRow{SettingsTopic::graphics, "TEXTURE FILTER", texture_filters, texture_filter_text,
                [](const Settings &s) -> double { return s.graphics.mipmaps ? s.graphics.anisotropy : 0; },
                [](Settings &s, double value) {
                    s.graphics.mipmaps = value != 0;
                    s.graphics.anisotropy = std::max(static_cast<int>(value), 1);
                }},
    SettingsRow{SettingsTopic::graphics, "PER-PIXEL LIGHT", off_on, off_on_text,
                [](const Settings &s) -> double { return s.graphics.pixel_lighting; },
                [](Settings &s, double value) { s.graphics.pixel_lighting = value != 0; }},
    SettingsRow{SettingsTopic::graphics, "AMB. OCCLUSION", occlusions,
                [](double value) { return named(std::array{"OFF", "LOW", "MEDIUM", "HIGH"}, value); },
                [](const Settings &s) { return static_cast<double>(s.graphics.ambient_occlusion); },
                [](Settings &s, double value) {
                    s.graphics.ambient_occlusion = static_cast<AmbientOcclusion>(static_cast<int>(value));
                }},
    SettingsRow{SettingsTopic::graphics, "SHADING", shadings,
                [](double value) { return named(std::array{"DITHER", "NONE", "SMOOTH"}, value); }, shading,
                set_shading},

    SettingsRow{SettingsTopic::world, "RENDER DISTANCE", render_distances,
                [](double value) {
                    return value == original_distance  ? "ORIGINAL"
                           : value == longest_distance ? "ENHANCED"
                                                       : number(value);
                },
                [](const Settings &s) -> double { return s.graphics.render_distance; },
                [](Settings &s, double value) { s.graphics.render_distance = static_cast<float>(value); }},
    SettingsRow{SettingsTopic::world, "FOG", fogs,
                [](double value) { return named(std::array{"CORNERS", "PIXEL DEPTH", "DISTANCE"}, value); },
                [](const Settings &s) { return static_cast<double>(s.graphics.fog); },
                [](Settings &s, double value) { s.graphics.fog = static_cast<FogMeasure>(static_cast<int>(value)); }},
    SettingsRow{SettingsTopic::world, "WATER", waters,
                [](double value) {
                    return same(value, custom_pair) ? "CUSTOM" : named(std::array{"ORIGINAL", "ENHANCED", "FULL"}, value);
                },
                water_look, set_water_look},

    SettingsRow{SettingsTopic::gameplay, "RELOAD ON DEATH", off_on, off_on_text,
                [](const Settings &s) -> double { return s.death_reload.enabled; },
                [](Settings &s, double value) { s.death_reload.enabled = value != 0; }},
    SettingsRow{SettingsTopic::gameplay, "COMPARE GEAR", off_on, off_on_text,
                [](const Settings &s) -> double { return s.gear_compare.enabled; },
                [](Settings &s, double value) { s.gear_compare.enabled = value != 0; }},
    SettingsRow{SettingsTopic::gameplay, "CURSOR MEMORY", off_on, off_on_text,
                [](const Settings &s) -> double { return s.cursor_memory.enabled; },
                [](Settings &s, double value) { s.cursor_memory.enabled = value != 0; }},
    SettingsRow{SettingsTopic::gameplay, "NPC DIALOGUE", off_on, off_on_text,
                [](const Settings &s) -> double { return s.conversation.enabled; },
                [](Settings &s, double value) { s.conversation.enabled = value != 0; }},
    SettingsRow{SettingsTopic::gameplay, "ENEMY TURN", enemy_turns,
                [](double value) { return value <= 1 ? "ORIGINAL" : "X" + number(value); },
                [](const Settings &s) -> double { return s.enemy_turn.multiplier; },
                [](Settings &s, double value) { s.enemy_turn.multiplier = static_cast<float>(value); }},
    SettingsRow{SettingsTopic::gameplay, "LANGUAGE", languages,
                [](double value) { return named(std::array{"ENGLISH", "RETRANSLATION", "JAPANESE, RESTART"}, value); },
                [](const Settings &s) { return static_cast<double>(s.text.language); },
                [](Settings &s, double value) { s.text.language = static_cast<TextLanguage>(static_cast<int>(value)); }},
    SettingsRow{SettingsTopic::gameplay, "FONT", off_on,
                [](double value) -> std::string { return value != 0 ? "MODERN" : "CLASSIC"; },
                [](const Settings &s) -> double { return modern_lettering(s.text); },
                [](Settings &s, double value) { s.text.font = value != 0 ? TextFont::modern : TextFont::classic; },
                [](const Settings &s) { return s.text.language != TextLanguage::retranslation; }},

    SettingsRow{SettingsTopic::controls, "CONTROLS", stick_modes,
                [](double value) { return named(std::array{"2D", "2D ACCEL", "3D"}, value); },
                stick_mode, set_stick_mode},
    SettingsRow{SettingsTopic::controls, "INVERTED CAMERA", off_on, off_on_text,
                [](const Settings &s) -> double { return s.analog.invert_pitch; },
                [](Settings &s, double value) { s.analog.invert_pitch = value != 0; },
                [](const Settings &s) { return s.analog.mode != StickMode::tank; }},
    SettingsRow{SettingsTopic::controls, "STICK SENS", stick_steps, sensitivity_text,
                [](const Settings &s) { return together(s.analog.turn_sensitivity, s.analog.pitch_sensitivity); },
                [](Settings &s, double value) {
                    s.analog.turn_sensitivity = s.analog.pitch_sensitivity = static_cast<float>(value);
                }},
    SettingsRow{SettingsTopic::controls, "MOUSE SENS", mouse_steps, sensitivity_text,
                [](const Settings &s) {
                    return together(s.mouse.turn_per_pixel / mouse_unit, s.mouse.pitch_per_pixel / mouse_unit);
                },
                [](Settings &s, double value) {
                    s.mouse.turn_per_pixel = s.mouse.pitch_per_pixel = static_cast<float>(value) * mouse_unit;
                },
                [](const Settings &s) { return s.mouse.enabled; }},
    SettingsRow{SettingsTopic::controls, "GYRO", off_on, off_on_text,
                [](const Settings &s) -> double {
                    return s.item_turn.gyro == s.mouse.gyro_aim ? s.mouse.gyro_aim : custom_pair;
                },
                [](Settings &s, double value) { s.item_turn.gyro = s.mouse.gyro_aim = value != 0; }},
    SettingsRow{SettingsTopic::controls, "SHORTCUTS", shortcut_pads,
                [](double value) { return named(std::array{"OFF", "ORIGINAL", "MODERN", "TRIGGERS"}, value); },
                shortcut_pad, set_shortcut_pad},
    SettingsRow{SettingsTopic::controls, "RUMBLE", rumbles,
                [](double value) { return named(std::array{"OFF", "ON", "HD"}, value); }, rumble, set_rumble},

    SettingsRow{SettingsTopic::sound, "3D AUDIO", positional_modes,
                [](double value) {
                    return named(std::array{"ORIGINAL", "SPEAKERS", "HEADPHONES"}, value);
                },
                [](const Settings &s) { return static_cast<double>(s.sound.positional); },
                [](Settings &s, double value) {
                    s.sound.positional = static_cast<PositionalMode>(static_cast<int>(value));
                }},
};

constexpr std::array<const char *, static_cast<std::size_t>(SettingsTopic::count)> topic_names = {
    "DISPLAY", "GRAPHICS", "WORLD", "GAMEPLAY", "CONTROLS", "SOUND"};

std::size_t wrapped(std::size_t at, int delta, std::size_t count) {
    if (count == 0)
        return 0;
    const auto size = static_cast<long long>(count);
    return static_cast<std::size_t>(((static_cast<long long>(at) + delta) % size + size) % size);
}
} // namespace

std::span<const SettingsRow> settings_rows() { return rows; }

double settings_next_step(const SettingsRow &row, double value, StepDirection direction) {
    const auto &steps = row.steps;
    if (steps.empty())
        return value;
    const auto here = std::ranges::find_if(steps, [value](double step) { return same(step, value); });
    if (here != steps.end())
        return steps[wrapped(static_cast<std::size_t>(here - steps.begin()), static_cast<int>(direction),
                             steps.size())];
    const auto above = std::ranges::upper_bound(steps, value);
    if (direction == StepDirection::forward)
        return above != steps.end() ? *above : steps.front();
    return above != steps.begin() ? *(above - 1) : steps.back();
}

SettingsPages::SettingsPages(std::span<const SettingsRow> rows) {
    for (std::size_t topic = 0; topic < topic_names.size(); ++topic) {
        Page page{static_cast<SettingsTopic>(topic), {}};
        for (const SettingsRow &row : rows)
            if (row.topic == page.topic)
                page.rows.push_back(&row);
        if (!page.rows.empty())
            pages_.push_back(std::move(page));
    }
}

void SettingsPages::open() { row_ = 0; }

void SettingsPages::move_row(int delta) { row_ = wrapped(row_, delta, rows().size()); }

void SettingsPages::move_topic(int delta) {
    page_ = wrapped(page_, delta, pages_.size());
    row_ = 0;
}

void SettingsPages::select_row(std::size_t row) {
    if (row < rows().size())
        row_ = row;
}

bool SettingsPages::step(StepDirection direction) {
    if (row_ >= rows().size())
        return false;
    const SettingsRow &row = *rows()[row_];
    Settings wanted = settings();
    if (row.window || (row.usable && !row.usable(wanted)))
        return false;
    const double from = row.get(wanted), to = settings_next_step(row, from, direction);
    if (same(from, to))
        return false;
    row.set(wanted, to);
    settings_try(wanted);
    return true;
}

std::string SettingsPages::title() const {
    if (pages_.empty())
        return "";
    return std::string(topic_names[static_cast<std::size_t>(pages_[page_].topic)]) + " " + std::to_string(page_ + 1) +
           "/" + std::to_string(pages_.size());
}

std::span<const SettingsRow *const> SettingsPages::rows() const {
    if (pages_.empty())
        return {};
    return pages_[page_].rows;
}
} // namespace kf
