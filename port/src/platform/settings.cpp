#include <kf/platform/settings.h>

#include <cJSON.h>

#include <array>
#include <cmath>
#include <fstream>
#include <memory>
#include <sstream>

namespace kf {
namespace {
Settings current;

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
constexpr std::array<NumberOption, 10> numbers = {{
    {"gameplay.enemy_turn", [](Settings &s) -> float & { return s.enemy_turn.multiplier; }, 1.0f, 4.0f},
    {"controls.analog.turn_sensitivity", [](Settings &s) -> float & { return s.analog.turn_sensitivity; }, 0.1f, 4.0f},
    {"controls.analog.pitch_sensitivity", [](Settings &s) -> float & { return s.analog.pitch_sensitivity; }, 0.1f, 4.0f},
    {"controls.analog.move_sensitivity", [](Settings &s) -> float & { return s.analog.move_sensitivity; }, 0.1f, 2.0f},
    {"controls.analog.look_deadzone", [](Settings &s) -> float & { return s.analog.look_deadzone; }, 0.0f, 0.9f},
    {"controls.analog.move_deadzone", [](Settings &s) -> float & { return s.analog.move_deadzone; }, 0.0f, 0.9f},
    {"controls.analog.look_curve", [](Settings &s) -> float & { return s.analog.look_curve; }, 0.5f, 4.0f},
    {"controls.analog.move_curve", [](Settings &s) -> float & { return s.analog.move_curve; }, 0.5f, 4.0f},
    {"controls.mouse.turn_per_pixel", [](Settings &s) -> float & { return s.mouse.turn_per_pixel; }, 0.05f, 20.0f},
    {"controls.mouse.pitch_per_pixel", [](Settings &s) -> float & { return s.mouse.pitch_per_pixel; }, 0.05f, 20.0f},
}};

struct WholeOption {
    const char *key;
    int &(*field)(Settings &);
    int lowest, highest;
};
constexpr std::array<WholeOption, 1> wholes = {{
    {"display.resolution_scale", [](Settings &s) -> int & { return s.display.resolution_scale; }, 1, 8},
}};

struct ToggleOption {
    const char *key;
    bool &(*field)(Settings &);
};
constexpr std::array<ToggleOption, 15> toggles = {{
    {"controls.rumble", [](Settings &s) -> bool & { return s.bow_rumble.enabled; }},
    {"controls.gyro_aim", [](Settings &s) -> bool & { return s.mouse.gyro_aim; }},
    {"gameplay.enemy_track", [](Settings &s) -> bool & { return s.enemy_turn.track; }},
    {"gameplay.gear_compare", [](Settings &s) -> bool & { return s.gear_compare.enabled; }},
    {"controls.item_turn", [](Settings &s) -> bool & { return s.item_turn.enabled; }},
    {"gameplay.npc_dialogue", [](Settings &s) -> bool & { return s.conversation.enabled; }},
    {"gameplay.cursor_memory", [](Settings &s) -> bool & { return s.cursor_memory.enabled; }},
    {"gameplay.reload_on_death", [](Settings &s) -> bool & { return s.death_reload.enabled; }},
    {"display.hud_at_edges", [](Settings &s) -> bool & { return s.display.hud_at_edges; }},
    {"display.true_color", [](Settings &s) -> bool & { return s.display.true_color; }},
    {"controls.analog.enabled", [](Settings &s) -> bool & { return s.analog.enabled; }},
    {"controls.analog.invert_turn", [](Settings &s) -> bool & { return s.analog.invert_turn; }},
    {"controls.analog.invert_pitch", [](Settings &s) -> bool & { return s.analog.invert_pitch; }},
    {"controls.mouse.look", [](Settings &s) -> bool & { return s.mouse.enabled; }},
    {"controls.mouse.invert_pitch", [](Settings &s) -> bool & { return s.mouse.invert_pitch; }},
}};

constexpr const char *stick_mode_key = "controls.analog.sticks";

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
        const double value = cJSON_IsNumber(item) ? item->valuedouble : NAN;
        if (!(value >= option.lowest && value <= option.highest)) {
            problems.push_back(std::string(option.key) + ": not a number from " + std::to_string(option.lowest) +
                               " to " + std::to_string(option.highest));
            continue;
        }
        option.field(settings) = static_cast<float>(value);
    }
}

void read_wholes(const cJSON *root, Settings &settings, std::vector<std::string> &problems) {
    for (const auto &option : wholes) {
        const cJSON *item = find(root, option.key);
        if (!item)
            continue;
        const double value = cJSON_IsNumber(item) ? item->valuedouble : NAN;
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
void read_input_lists(const cJSON *root, const std::string &path, KeyLists &lists, std::vector<std::string> &problems) {
    const cJSON *table = find(root, path);
    if (!table)
        return;
    if (!cJSON_IsObject(table)) {
        problems.push_back(path + ": not an object of pad buttons");
        return;
    }
    for (const cJSON *button = table->child; button; button = button->next) {
        const std::string name = button->string ? button->string : "";
        if (!pad_action_named(name)) {
            problems.push_back(path + "." + name + ": not a pad button");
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

void read_map_key(const cJSON *root, Settings &settings, std::vector<std::string> &problems) {
    const cJSON *item = find(root, "controls.map_key");
    if (!item)
        return;
    if (!cJSON_IsString(item)) {
        problems.emplace_back("controls.map_key: not a key name");
        return;
    }
    settings.map_key = item->valuestring;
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
} // namespace

SettingsRead settings_parse(const std::string &text) {
    SettingsRead read;
    const Json root(cJSON_Parse(text.c_str()));
    if (!root || !cJSON_IsObject(root.get())) {
        read.problems.emplace_back("not a JSON object");
        return read;
    }
    read_numbers(root.get(), read.settings, read.problems);
    read_wholes(root.get(), read.settings, read.problems);
    read_toggles(root.get(), read.settings, read.problems);
    read_stick_mode(root.get(), read.settings.analog, read.problems);
    read_aspect(root.get(), read.settings, read.problems);
    read_input_lists(root.get(), "controls.keys", read.settings.keys, read.problems);
    read_input_lists(root.get(), "controls.buttons", read.settings.buttons, read.problems);
    read_map_key(root.get(), read.settings, read.problems);
    return read;
}

std::vector<std::string> settings_load(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    if (!file)
        return {}; // no file: the defaults
    std::ostringstream text;
    text << file.rdbuf();
    SettingsRead read = settings_parse(text.str());
    current = read.settings;
    analog_set_options(current.analog);
    for (auto &problem : read.problems)
        problem = path + ": " + problem;
    return read.problems;
}

const Settings &settings() { return current; }
} // namespace kf
