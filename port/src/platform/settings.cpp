#include <kf/platform/settings.h>
#include <kf/platform/settings_file.h>

#include <cJSON.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <map>
#include <memory>
#include <span>
#include <sstream>
#include <string_view>

namespace kf {
namespace {
Settings current; // what the game runs with
Settings kept;    // what settings.json says: current, less what is not saved yet
std::string file_path;
void (*apply_settings)(const Settings &) = nullptr;

struct JsonDeleter {
    void operator()(cJSON *json) const { cJSON_Delete(json); }
};
using Json = std::unique_ptr<cJSON, JsonDeleter>;

// A new option is a new row.
struct NumberOption {
    const char *key;
    float &(*field)(Settings &);
    float lowest, highest;
};
constexpr auto numbers = std::to_array<NumberOption>({
    {"graphics.render_distance", [](Settings &s) -> float & { return s.graphics.render_distance; }, 10.5f, 15.0f},
    {"graphics.enhancement_distance", [](Settings &s) -> float & { return s.graphics.enhancement_distance; }, 0.0f, 16.0f},
    {"interface.scale", [](Settings &s) -> float & { return s.interface.scale; }, 0.5f, 3.0f},
    {"sound.volume", [](Settings &s) -> float & { return s.sound.volume; }, 0.0f, 1.0f},
    {"sound.game_volume", [](Settings &s) -> float & { return s.sound.game_volume; }, 0.0f, 1.0f},
    {"sound.movie_volume", [](Settings &s) -> float & { return s.sound.movie_volume; }, 0.0f, 1.0f},
    {"controls.analog.look_acceleration_max", [](Settings &s) -> float & { return s.analog.look_acceleration_max; }, 1.0f, 4.0f},
    {"controls.analog.look_acceleration_s", [](Settings &s) -> float & { return s.analog.look_acceleration_s; }, 0.0f, 2.0f},
    {"debug.noclip_speed", [](Settings &s) -> float & { return s.debug.flight.speed_per_s; }, 20.0f, 8000.0f},
    {"debug.noclip_fast", [](Settings &s) -> float & { return s.debug.flight.fast_multiplier; }, 1.0f, 10.0f},
    {"debug.noclip_glide_s", [](Settings &s) -> float & { return s.debug.flight.glide_s; }, 0.05f, 2.0f},
    {"debug.noclip_trail_s", [](Settings &s) -> float & { return s.debug.flight.trail_s; }, 0.05f, 2.0f},
    {"debug.speed_multiplier", [](Settings &s) -> float & { return s.debug.speed_multiplier; }, 0.25f, 8.0f},
    {"gameplay.enemy_turn", [](Settings &s) -> float & { return s.enemy_turn.multiplier; }, 1.0f, 8.0f},
    {"controls.analog.turn_sensitivity", [](Settings &s) -> float & { return s.analog.turn_sensitivity; }, 0.1f, 4.0f},
    {"controls.analog.pitch_sensitivity", [](Settings &s) -> float & { return s.analog.pitch_sensitivity; }, 0.1f, 4.0f},
    {"controls.analog.move_sensitivity", [](Settings &s) -> float & { return s.analog.move_sensitivity; }, 0.1f, 2.0f},
    {"controls.analog.look_deadzone", [](Settings &s) -> float & { return s.analog.look_deadzone; }, 0.0f, 0.9f},
    {"controls.analog.move_deadzone", [](Settings &s) -> float & { return s.analog.move_deadzone; }, 0.0f, 0.9f},
    {"controls.analog.look_curve", [](Settings &s) -> float & { return s.analog.look_curve; }, 0.5f, 4.0f},
    {"controls.analog.move_curve", [](Settings &s) -> float & { return s.analog.move_curve; }, 0.5f, 4.0f},
    {"controls.mouse.turn_per_pixel", [](Settings &s) -> float & { return s.mouse.turn_per_pixel; }, 0.05f, 20.0f},
    {"controls.mouse.pitch_per_pixel", [](Settings &s) -> float & { return s.mouse.pitch_per_pixel; }, 0.05f, 20.0f},
});

struct WholeOption {
    const char *key;
    int &(*field)(Settings &);
    int lowest, highest;
};
constexpr std::array<WholeOption, 7> wholes = {{
    {"display.frame_rate", [](Settings &s) -> int & { return s.display.frame_rate; }, 0, 1000},
    {"graphics.anisotropy", [](Settings &s) -> int & { return s.graphics.anisotropy; }, 1, 16},
    {"gameplay.message_fade", [](Settings &s) -> int & { return s.conversation.fade_vblanks; }, 1, 4},
    {"gameplay.reload_slot", [](Settings &s) -> int & { return s.death_reload.slot; }, 0, 3},
    {"interface.setup_seen", [](Settings &s) -> int & { return s.interface.setup_seen; }, 0, 1000},
    {"gameplay.state_slot", [](Settings &s) -> int & { return s.save_states.slot; }, 0, verdite::state_slot_count - 1},
    {"display.resolution_scale", [](Settings &s) -> int & { return s.display.resolution_scale; }, 1, 8},
}};

struct ToggleOption {
    const char *key;
    bool &(*field)(Settings &);
};
constexpr auto toggles = std::to_array<ToggleOption>({
    {"graphics.mipmaps", [](Settings &s) -> bool & { return s.graphics.mipmaps; }},
    {"graphics.pixel_lighting", [](Settings &s) -> bool & { return s.graphics.pixel_lighting; }},
    {"graphics.even_fog", [](Settings &s) -> bool & { return s.graphics.even_fog; }},
    {"graphics.waves", [](Settings &s) -> bool & { return s.graphics.waves; }},
    {"graphics.glowing_spells", [](Settings &s) -> bool & { return s.graphics.glowing_spells; }},
    {"graphics.reflections", [](Settings &s) -> bool & { return s.graphics.reflections; }},
    {"graphics.murk", [](Settings &s) -> bool & { return s.graphics.murk; }},
    {"graphics.perspective", [](Settings &s) -> bool & { return s.graphics.perspective; }},
    {"graphics.subpixel", [](Settings &s) -> bool & { return s.graphics.subpixel; }},
    {"graphics.depth_buffer", [](Settings &s) -> bool & { return s.graphics.depth_buffer; }},
    {"interface.show_fps", [](Settings &s) -> bool & { return s.interface.show_fps; }},
    {"interface.update_check", [](Settings &s) -> bool & { return s.interface.update_check; }},
    {"display.dither", [](Settings &s) -> bool & { return s.display.dither; }},
    {"display.downsample", [](Settings &s) -> bool & { return s.display.downsample; }},
    {"display.crt", [](Settings &s) -> bool & { return s.display.crt; }},
    {"controls.analog.look_acceleration", [](Settings &s) -> bool & { return s.analog.look_acceleration; }},
    {"gameplay.hit_flash", [](Settings &s) -> bool & { return s.hit_flash.enabled; }},
    {"gameplay.shortcuts", [](Settings &s) -> bool & { return s.shortcuts.enabled; }},
    {"gameplay.shortcuts_fade", [](Settings &s) -> bool & { return s.shortcuts.fades; }},
    {"gameplay.gold_pickup", [](Settings &s) -> bool & { return s.gold_pickup.enabled; }},
    {"gameplay.pause_in_background", [](Settings &s) -> bool & { return s.pause_in_background; }},
    {"sound.muted", [](Settings &s) -> bool & { return s.sound.muted; }},
    {"interface.language_asked", [](Settings &s) -> bool & { return s.interface.language_asked; }},
    {"text.pictures", [](Settings &s) -> bool & { return s.text.pictures; }},
    {"text.normal_case", [](Settings &s) -> bool & { return s.text.normal_case; }},
    {"text.proportional_pictures", [](Settings &s) -> bool & { return s.text.proportional_pictures; }},
    {"text.proportional_menus", [](Settings &s) -> bool & { return s.text.proportional_menus; }},
    {"text.shadow_pictures", [](Settings &s) -> bool & { return s.text.shadow_pictures; }},
    {"text.retranslated_pictures", [](Settings &s) -> bool & { return s.text.retranslated_pictures; }},
    {"text.retranslated_labels", [](Settings &s) -> bool & { return s.text.retranslated_labels; }},
    {"text.workbook_at_start", [](Settings &s) -> bool & { return s.text.workbook_at_start; }},
    {"text.shadow_menus", [](Settings &s) -> bool & { return s.text.shadow_menus; }},
    {"map.enabled", [](Settings &s) -> bool & { return s.map.enabled; }},
    {"map.fill_in", [](Settings &s) -> bool & { return s.map.fill_in; }},
    {"debug.enabled", [](Settings &s) -> bool & { return s.debug.enabled; }},
    {"debug.hotkeys", [](Settings &s) -> bool & { return s.debug.hotkeys; }},
    {"debug.noclip_invert_vertical", [](Settings &s) -> bool & { return s.debug.flight.invert_rise; }},
    {"debug.noclip_invert_strafe", [](Settings &s) -> bool & { return s.debug.flight.invert_strafe; }},
    {"controls.rumble", [](Settings &s) -> bool & { return s.bow_rumble.enabled; }},
    {"controls.rumble_hd", [](Settings &s) -> bool & { return s.bow_rumble.detailed; }},
    {"controls.gyro_aim", [](Settings &s) -> bool & { return s.mouse.gyro_aim; }},
    {"gameplay.enemy_track", [](Settings &s) -> bool & { return s.enemy_turn.track; }},
    {"gameplay.gear_compare", [](Settings &s) -> bool & { return s.gear_compare.enabled; }},
    {"controls.item_turn", [](Settings &s) -> bool & { return s.item_turn.enabled; }},
    {"controls.item_turn_gyro", [](Settings &s) -> bool & { return s.item_turn.gyro; }},
    {"gameplay.npc_dialogue", [](Settings &s) -> bool & { return s.conversation.enabled; }},
    {"gameplay.dialogue_keep_pose", [](Settings &s) -> bool & { return s.conversation.keep_pose; }},
    {"gameplay.dialogue_guard_menu", [](Settings &s) -> bool & { return s.conversation.guard_menu; }},
    {"gameplay.cursor_items", [](Settings &s) -> bool & { return s.cursor_memory.items; }},
    {"gameplay.cursor_magic", [](Settings &s) -> bool & { return s.cursor_memory.magic; }},
    {"gameplay.cursor_equipped", [](Settings &s) -> bool & { return s.cursor_memory.equipped; }},
    {"gameplay.cursor_memory", [](Settings &s) -> bool & { return s.cursor_memory.enabled; }},
    {"gameplay.reload_on_death", [](Settings &s) -> bool & { return s.death_reload.enabled; }},
    {"display.fullscreen", [](Settings &s) -> bool & { return s.display.fullscreen; }},
    {"display.borderless", [](Settings &s) -> bool & { return s.display.borderless; }},
    {"display.hud_at_edges", [](Settings &s) -> bool & { return s.display.hud_at_edges; }},
    {"display.true_color", [](Settings &s) -> bool & { return s.display.true_color; }},
    {"controls.analog.enabled", [](Settings &s) -> bool & { return s.analog.enabled; }},
    {"controls.analog.look", [](Settings &s) -> bool & { return s.analog.look; }},
    {"controls.analog.move", [](Settings &s) -> bool & { return s.analog.move; }},
    {"controls.analog.look_ease", [](Settings &s) -> bool & { return s.analog.look_ease; }},
    {"controls.analog.look_stops", [](Settings &s) -> bool & { return s.analog.look_stops; }},
    {"controls.analog.invert_strafe", [](Settings &s) -> bool & { return s.analog.invert_strafe; }},
    {"controls.analog.invert_forward", [](Settings &s) -> bool & { return s.analog.invert_forward; }},
    {"controls.analog.invert_turn", [](Settings &s) -> bool & { return s.analog.invert_turn; }},
    {"controls.analog.invert_pitch", [](Settings &s) -> bool & { return s.analog.invert_pitch; }},
    {"controls.mouse.look", [](Settings &s) -> bool & { return s.mouse.enabled; }},
    {"controls.mouse.invert_pitch", [](Settings &s) -> bool & { return s.mouse.invert_pitch; }},
});

// One of a few named choices. The first name of a value is the one written.
struct Choice {
    std::string_view name;
    int value;
};
constexpr int choice(auto value) { return static_cast<int>(value); }
constexpr std::array<Choice, 4> interpolation_choices = {{
    {"gaussian", choice(Interpolation::gaussian)},
    {"gauss", choice(Interpolation::gaussian)},
    {"cubic", choice(Interpolation::cubic)},
    {"sinc", choice(Interpolation::sinc)},
}};
constexpr std::array<Choice, 4> reverb_choices = {{
    {"original", choice(ReverbMode::legacy)},
    {"hardware", choice(ReverbMode::hardware)},
    {"enhanced", choice(ReverbMode::enhanced)},
    {"legacy", choice(ReverbMode::legacy)},
}};
constexpr std::array<Choice, 4> positional_choices = {{
    {"original", choice(PositionalMode::original)},
    {"off", choice(PositionalMode::original)},
    {"speakers", choice(PositionalMode::speakers)},
    {"headphones", choice(PositionalMode::headphones)},
}};
constexpr std::array<Choice, 4> occlusion_choices = {{
    {"off", choice(AmbientOcclusion::off)},
    {"low", choice(AmbientOcclusion::low)},
    {"medium", choice(AmbientOcclusion::medium)},
    {"high", choice(AmbientOcclusion::high)},
}};
constexpr std::array<Choice, 3> fog_choices = {{
    {"corners", choice(FogMeasure::corners)},
    {"depth", choice(FogMeasure::depth)},
    {"distance", choice(FogMeasure::distance)},
}};
constexpr std::array<Choice, 3> pad_scheme_choices = {{
    {"original", choice(PadScheme::original)},
    {"modern", choice(PadScheme::modern)},
    {"modern_triggers", choice(PadScheme::modern_triggers)},
}};
constexpr std::array<Choice, 2> font_choices = {{
    {"classic", choice(TextFont::classic)},
    {"modern", choice(TextFont::modern)},
}};
constexpr std::array<Choice, 3> language_choices = {{
    {"english", choice(TextLanguage::english)},
    {"retranslation", choice(TextLanguage::retranslation)},
    {"japanese", choice(TextLanguage::japanese)},
}};
constexpr std::array<Choice, 7> capture_key_choices = {{ // as SDL names them, less "none"
    {"none", choice(CaptureKey::none)},
    {"Escape", choice(CaptureKey::escape)},
    {"Tab", choice(CaptureKey::tab)},
    {"`", choice(CaptureKey::grave)},
    {"F9", choice(CaptureKey::f9)},
    {"F10", choice(CaptureKey::f10)},
    {"F12", choice(CaptureKey::f12)},
}};
constexpr std::array<Choice, 3> interface_language_choices = {{ // main's codes
    {"en", choice(InterfaceLanguage::english)},
    {"pt-BR", choice(InterfaceLanguage::portuguese)},
    {"es-419", choice(InterfaceLanguage::spanish)},
}};
constexpr std::array<Choice, 8> accent_choices = {{
    {"gold", choice(InterfaceAccent::gold)},
    {"blue", choice(InterfaceAccent::blue)},
    {"purple", choice(InterfaceAccent::purple)},
    {"crimson", choice(InterfaceAccent::crimson)},
    {"emerald", choice(InterfaceAccent::emerald)},
    {"amber", choice(InterfaceAccent::amber)},
    {"teal", choice(InterfaceAccent::teal)},
    {"slate", choice(InterfaceAccent::slate)},
}};
constexpr std::array<Choice, 5> background_choices = {{
    {"navy", choice(InterfaceBackground::navy)},
    {"dark", choice(InterfaceBackground::dark)},
    {"black", choice(InterfaceBackground::black)},
    {"gray", choice(InterfaceBackground::gray)},
    {"light", choice(InterfaceBackground::light)},
}};
constexpr std::array<Choice, 2> shortcut_label_choices = {{{"keyboard", 1}, {"controller", 0}}};
struct ChoiceOption {
    const char *key;
    const char *environment; // overrides the file for a run; may be null
    std::span<const Choice> choices;
    int (*get)(const Settings &);
    void (*set)(Settings &, int);
};
constexpr std::array<ChoiceOption, 13> choice_options = {{
    {"controls.mouse.capture_key", nullptr, capture_key_choices,
     [](const Settings &s) { return choice(s.mouse.capture_key); },
     [](Settings &s, int value) { s.mouse.capture_key = static_cast<CaptureKey>(value); }},
    {"interface.language", nullptr, interface_language_choices,
     [](const Settings &s) { return choice(s.interface.language); },
     [](Settings &s, int value) { s.interface.language = static_cast<InterfaceLanguage>(value); }},
    {"interface.accent", nullptr, accent_choices, [](const Settings &s) { return choice(s.interface.accent); },
     [](Settings &s, int value) { s.interface.accent = static_cast<InterfaceAccent>(value); }},
    {"interface.background", nullptr, background_choices,
     [](const Settings &s) { return choice(s.interface.background); },
     [](Settings &s, int value) { s.interface.background = static_cast<InterfaceBackground>(value); }},
    {"text.language", "KF_LANGUAGE", language_choices, [](const Settings &s) { return choice(s.text.language); },
     [](Settings &s, int value) { s.text.language = static_cast<TextLanguage>(value); }},
    {"text.font", "KF_FONT", font_choices, [](const Settings &s) { return choice(s.text.font); },
     [](Settings &s, int value) { s.text.font = static_cast<TextFont>(value); }},
    {"gameplay.shortcuts_pad", "KF_SHORTCUTS_PAD", pad_scheme_choices,
     [](const Settings &s) { return choice(s.shortcuts.pad); },
     [](Settings &s, int value) { s.shortcuts.pad = static_cast<PadScheme>(value); }},
    {"gameplay.shortcuts_labels", "KF_SHORTCUTS_LABELS", shortcut_label_choices,
     [](const Settings &s) { return s.shortcuts.key_labels ? 1 : 0; },
     [](Settings &s, int value) { s.shortcuts.key_labels = value != 0; }},
    {"graphics.ambient_occlusion", "KF_AO", occlusion_choices,
     [](const Settings &s) { return choice(s.graphics.ambient_occlusion); },
     [](Settings &s, int value) { s.graphics.ambient_occlusion = static_cast<AmbientOcclusion>(value); }},
    {"graphics.fog", "KF_FOG", fog_choices, [](const Settings &s) { return choice(s.graphics.fog); },
     [](Settings &s, int value) { s.graphics.fog = static_cast<FogMeasure>(value); }},
    {"sound.interpolation", "KF_SPU_INTERP", interpolation_choices,
     [](const Settings &s) { return choice(s.sound.interpolation); },
     [](Settings &s, int value) { s.sound.interpolation = static_cast<Interpolation>(value); }},
    {"sound.reverb", "KF_REVERB", reverb_choices, [](const Settings &s) { return choice(s.sound.reverb); },
     [](Settings &s, int value) { s.sound.reverb = static_cast<ReverbMode>(value); }},
    {"sound.positional", "KF_POSAUDIO", positional_choices,
     [](const Settings &s) { return choice(s.sound.positional); },
     [](Settings &s, int value) { s.sound.positional = static_cast<PositionalMode>(value); }},
}};

constexpr const char *stick_mode_key = "controls.analog.sticks";
// A name or a path, any text.
struct TextOption {
    const char *key;
    std::string &(*field)(Settings &);
};
constexpr std::array<TextOption, 5> text_options = {{
    {"controls.gamepad", [](Settings &s) -> std::string & { return s.gamepad; }},
    {"map.pad_button", [](Settings &s) -> std::string & { return s.map.pad_button; }},
    {"controls.map_key", [](Settings &s) -> std::string & { return s.map_key; }},
    {"disc.image", [](Settings &s) -> std::string & { return s.disc_image; }},
    {"text.japanese_disc", [](Settings &s) -> std::string & { return s.text.japanese_disc; }},
}};
constexpr const char *keys_path = "controls.keys";
constexpr const char *buttons_path = "controls.buttons";
constexpr const char *shortcut_keys_path = "controls.shortcut_keys";
bool pad_button_named(std::string_view name) { return pad_action_named(name).has_value(); }

struct AspectChoice {
    const char *name;
    int margin_columns; // (240 * aspect - 320) / 2, rounded
};
constexpr const char *aspect_key = "display.aspect";
constexpr std::array<AspectChoice, 4> aspects = {{{"4:3", 0}, {"16:10", 32}, {"16:9", 53}, {"21:9", 120}}};

// The item at a dotted path, or null.
const cJSON *find(const cJSON *root, const std::string &key) {
    const cJSON *item = root;
    std::size_t start = 0;
    while (item && start <= key.size()) {
        const std::size_t dot = std::min(key.find('.', start), key.size());
        item = cJSON_GetObjectItemCaseSensitive(item, key.substr(start, dot - start).c_str());
        start = dot + 1;
    }
    return item;
}

void read_numbers(const cJSON *root, Settings &settings, std::vector<std::string> &problems) {
    for (const auto &option : numbers) {
        const cJSON *item = find(root, option.key);
        if (!item)
            continue;
        // As it is held: 0.1 in the file is no less than 0.1f.
        const float value = cJSON_IsNumber(item) ? static_cast<float>(item->valuedouble) : NAN;
        if (!(value >= option.lowest && value <= option.highest)) {
            problems.push_back(std::string(option.key) + ": not a number from " + std::to_string(option.lowest) +
                               " to " + std::to_string(option.highest));
            continue;
        }
        option.field(settings) = value;
    }
}

void read_wholes(const cJSON *root, Settings &settings, std::vector<std::string> &problems) {
    for (const auto &option : wholes) {
        const cJSON *item = find(root, option.key);
        if (!item)
            continue;
        // As it is held: 0.1 in the file is no less than 0.1f.
        const float value = cJSON_IsNumber(item) ? static_cast<float>(item->valuedouble) : NAN;
        if (!(value >= option.lowest && value <= option.highest) || value != std::floor(value)) {
            problems.push_back(std::string(option.key) + ": not a whole number from " + std::to_string(option.lowest) +
                               " to " + std::to_string(option.highest));
            continue;
        }
        option.field(settings) = static_cast<int>(value);
    }
}

void read_toggles(const cJSON *root, Settings &settings, std::vector<std::string> &problems) {
    for (const auto &option : toggles) {
        const cJSON *item = find(root, option.key);
        if (!item)
            continue;
        if (!cJSON_IsBool(item)) {
            problems.push_back(std::string(option.key) + ": not true or false");
            continue;
        }
        option.field(settings) = cJSON_IsTrue(item);
    }
}

// Makes the choice called name, or says what the choices are.
void choose(const ChoiceOption &option, const char *source, std::string_view name, Settings &settings,
            std::vector<std::string> &problems) {
    std::string names;
    for (const Choice &choice : option.choices) {
        if (choice.name == name) {
            option.set(settings, choice.value);
            return;
        }
        names += (names.empty() ? "" : ", ") + std::string(choice.name);
    }
    problems.push_back(std::string(source) + ": not one of " + names);
}

void read_choices(const cJSON *root, Settings &settings, std::vector<std::string> &problems) {
    for (const auto &option : choice_options)
        if (const cJSON *item = find(root, option.key))
            choose(option, option.key, cJSON_IsString(item) ? item->valuestring : "", settings, problems);
}

void read_environment(Settings &settings, std::vector<std::string> &problems) {
    for (const auto &option : choice_options)
        if (const char *name = option.environment ? std::getenv(option.environment) : nullptr; name && *name)
            choose(option, option.environment, name, settings, problems);
}

void read_stick_mode(const cJSON *root, AnalogOptions &options, std::vector<std::string> &problems) {
    const cJSON *item = find(root, stick_mode_key);
    if (!item)
        return;
    const std::string value = cJSON_IsString(item) ? item->valuestring : "";
    if (value == "twin")
        options.mode = StickMode::twin;
    else if (value == "tank")
        options.mode = StickMode::tank;
    else
        problems.push_back(std::string(stick_mode_key) + ": not \"twin\" or \"tank\"");
}
// A pad button's input lists at path (controls.keys, controls.buttons).
// known: whether a list may have that name.
void read_input_lists(const cJSON *root, const std::string &path, bool (*known)(std::string_view), KeyLists &lists,
                      std::vector<std::string> &problems) {
    const cJSON *table = find(root, path);
    if (!table)
        return;
    if (!cJSON_IsObject(table)) {
        problems.push_back(path + ": not an object of lists of names");
        return;
    }
    for (const cJSON *button = table->child; button; button = button->next) {
        const std::string name = button->string ? button->string : "";
        if (!known(name)) {
            problems.push_back(std::string(path).append(".").append(name).append(": nothing of that name"));
            continue;
        }
        std::vector<std::string> names;
        bool good = cJSON_IsArray(button);
        for (const cJSON *input = good ? button->child : nullptr; input; input = input->next)
            if (cJSON_IsString(input))
                names.emplace_back(input->valuestring);
            else
                good = false;
        if (!good) {
            problems.push_back(path + "." + name + ": not a list of names");
            continue;
        }
        lists[name] = names;
    }
}

void read_texts(const cJSON *root, Settings &settings, std::vector<std::string> &problems) {
    for (const auto &option : text_options) {
        const cJSON *item = find(root, option.key);
        if (!item)
            continue;
        if (cJSON_IsString(item))
            option.field(settings) = item->valuestring;
        else
            problems.push_back(std::string(option.key) + ": not a text");
    }
}

void read_aspect(const cJSON *root, Settings &settings, std::vector<std::string> &problems) {
    const cJSON *item = find(root, aspect_key);
    if (!item)
        return;
    const std::string value = cJSON_IsString(item) ? item->valuestring : "";
    for (const auto &aspect : aspects)
        if (value == aspect.name) {
            settings.display.margin_columns = aspect.margin_columns;
            return;
        }
    problems.push_back(std::string(aspect_key) + ": not \"4:3\", \"16:10\", \"16:9\" or \"21:9\"");
}

// Every option root has a key for.
void read_options(const cJSON *root, Settings &settings, std::vector<std::string> &problems) {
    read_numbers(root, settings, problems);
    read_wholes(root, settings, problems);
    read_toggles(root, settings, problems);
    read_choices(root, settings, problems);
    read_stick_mode(root, settings.analog, problems);
    read_aspect(root, settings, problems);
    read_input_lists(root, keys_path, pad_button_named, settings.keys, problems);
    read_input_lists(root, buttons_path, pad_button_named, settings.buttons, problems);
    read_input_lists(root, shortcut_keys_path, shortcut_key_named, settings.shortcuts.keys, problems);
    read_texts(root, settings, problems);
}

std::string json_string(const std::string &text) {
    const Json item(cJSON_CreateString(text.c_str()));
    const std::unique_ptr<char, void (*)(void *)> printed(item ? cJSON_PrintUnformatted(item.get()) : nullptr,
                                                          cJSON_free);
    return printed ? printed.get() : "\"\"";
}

// The shortest text that reads back as value.
std::string json_number(float value) {
    std::array<char, 32> text{};
    const auto end = std::to_chars(text.data(), text.data() + text.size(), value);
    return {text.data(), end.ptr};
}

// Every option as settings.json holds it: its key and its value's JSON text.
using StoredTexts = std::map<std::string, std::string>;

void store_input_lists(StoredTexts &texts, const std::string &path, const KeyLists &lists) {
    for (const auto &[button, names] : lists) {
        std::string list = "[";
        for (const std::string &name : names) {
            if (list.size() > 1)
                list += ',';
            list += json_string(name);
        }
        list += ']';
        texts.insert_or_assign(std::string(path).append(".").append(button), list);
    }
}

StoredTexts stored_texts(Settings settings) {
    StoredTexts texts;
    for (const auto &option : numbers)
        texts[option.key] = json_number(option.field(settings));
    for (const auto &option : wholes)
        texts[option.key] = std::to_string(option.field(settings));
    for (const auto &option : toggles)
        texts[option.key] = option.field(settings) ? "true" : "false";
    for (const auto &option : choice_options) {
        const auto named = std::ranges::find(option.choices, option.get(settings), &Choice::value);
        if (named != option.choices.end())
            texts[option.key] = json_string(std::string(named->name));
    }
    texts[stick_mode_key] = settings.analog.mode == StickMode::tank ? "\"tank\"" : "\"twin\"";
    for (const auto &aspect : aspects)
        if (aspect.margin_columns == settings.display.margin_columns)
            texts[aspect_key] = json_string(aspect.name);
    for (const auto &option : text_options)
        texts[option.key] = json_string(option.field(settings));
    store_input_lists(texts, keys_path, settings.keys);
    store_input_lists(texts, buttons_path, settings.buttons);
    store_input_lists(texts, shortcut_keys_path, settings.shortcuts.keys);
    return texts;
}

// What takes the file from one set of values to another: only the options that
// differ, and a value that is the default is no key.
std::vector<SettingEdit> edits_between(const Settings &from, const Settings &to) {
    const StoredTexts old_texts = stored_texts(from), new_texts = stored_texts(to), defaults = stored_texts({});
    const auto text_of = [](const StoredTexts &texts, const std::string &key) -> std::optional<std::string> {
        const auto at = texts.find(key);
        return at == texts.end() ? std::nullopt : std::optional(at->second);
    };
    std::vector<SettingEdit> edits;
    for (const auto &[key, text] : new_texts)
        if (text_of(old_texts, key) != text)
            edits.push_back({key, text_of(defaults, key) == text ? std::nullopt : std::optional(text)});
    for (const auto &[key, text] : old_texts)
        if (!new_texts.contains(key))
            edits.push_back({key, std::nullopt});
    return edits;
}

// Saves what differs from what the file says. Without a file (a test, before
// settings_load) there is nothing to write.
std::optional<std::string> save(const Settings &wanted) {
    const std::vector<SettingEdit> edits = edits_between(kept, wanted);
    if (!edits.empty() && !file_path.empty())
        if (auto problem = settings_file_edit(file_path, edits))
            return problem;
    kept = wanted;
    return std::nullopt;
}
} // namespace

SettingsRead settings_parse(const std::string &text) {
    SettingsRead read;
    const Json root(cJSON_Parse(text.c_str()));
    if (!root || !cJSON_IsObject(root.get())) {
        read.problems.emplace_back("not a JSON object");
        return read;
    }
    read_options(root.get(), read.settings, read.problems);
    return read;
}

std::vector<std::string> settings_load(const std::string &path) {
    file_path = path;
    current = kept = {};
    SettingsRead read;
    if (std::ifstream file(path, std::ios::binary); file) { // no file: the defaults
        std::ostringstream text;
        text << file.rdbuf();
        read = settings_parse(text.str());
        for (auto &problem : read.problems)
            problem.insert(0, path + ": ");
    }
    // Kept too, so a variable set for one run is never written to the file.
    read_environment(read.settings, read.problems);
    current = kept = read.settings;
    return read.problems;
}

const Settings &settings() { return current; }

void settings_on_change(void (*apply)(const Settings &)) {
    apply_settings = apply;
    if (apply_settings)
        apply_settings(current);
}

void settings_try(const Settings &wanted) {
    current = wanted;
    if (apply_settings)
        apply_settings(current);
}

bool settings_unsaved() { return !edits_between(kept, current).empty(); }

std::optional<std::string> settings_keep() { return save(current); }

void settings_put_back() {
    if (settings_unsaved())
        settings_try(kept);
}

std::optional<std::string> settings_change(const std::function<void(Settings &)> &change) {
    Settings tried = current, saved = kept;
    change(tried);
    change(saved);
    settings_try(tried);
    return save(saved);
}

std::optional<std::string> settings_change_key(const std::string &key, const std::string &json) {
    if (!stored_texts(current).contains(key))
        return key + ": no such option";
    // Read as the file would be, so the value is checked the same way.
    const SettingEdit edit[] = {{key, json}};
    const auto text = settings_text_edited("{}", edit);
    if (!text)
        return key + ": not a JSON value";
    if (const SettingsRead read = settings_parse(*text); !read.problems.empty())
        return read.problems.front();
    return settings_change([&](Settings &changed) {
        const Json root(cJSON_Parse(text->c_str()));
        std::vector<std::string> none;
        read_options(root.get(), changed, none);
    });
}
} // namespace kf
