// Unit tests for settings.json's reading and writing (port/include/kf/platform/settings.h,
// settings_file.h).
#include <kf/platform/settings.h>
#include <kf/platform/settings_file.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <unistd.h>

using namespace kf;

namespace {
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

void empty_object_is_the_defaults() {
    const SettingsRead read = settings_parse("{}");
    expect(read.problems.empty(), "{}: no problems");
    expect(read.settings.analog.enabled && read.settings.analog.mode == StickMode::twin, "{}: defaults");
    expect(read.settings.display.margin_columns == 53 && !read.settings.display.hud_at_edges, "{}: 16:9, the HUD in");
    expect(read.settings.enemy_turn.multiplier == 1.0f, "{}: the game's own turn speed");
    expect(settings_parse(R"({"gameplay": {"enemy_turn": 8}})").problems.empty(), "the turn speed goes to x8");
}

void reads_each_kind() {
    const SettingsRead read = settings_parse(R"({"controls": {"analog": {
        "enabled": false, "sticks": "tank", "turn_sensitivity": 2.5, "invert_pitch": true}}, "other": 1})");
    expect(read.problems.empty(), "valid: no problems");
    expect(!read.settings.analog.enabled, "toggle read");
    expect(read.settings.analog.mode == StickMode::tank, "choice read");
    expect(read.settings.analog.turn_sensitivity == 2.5f, "number read");
    expect(read.settings.analog.invert_pitch, "second toggle read");
    expect(read.settings.analog.move_sensitivity == 1.0f, "unnamed option stays default");
}

void bad_values_keep_defaults() {
    const SettingsRead read = settings_parse(R"({"controls": {"analog": {
        "enabled": 1, "sticks": "both", "turn_sensitivity": 99, "look_curve": "steep"}}})");
    expect(read.problems.size() == 4, "four problems");
    expect(read.settings.analog.enabled, "wrong type: default");
    expect(read.settings.analog.mode == StickMode::twin, "unknown choice: default");
    expect(read.settings.analog.turn_sensitivity == 1.0f, "out of range: default");
}

void text_options() {
    const SettingsRead read = settings_parse(R"({"text": {"font": "classic", "language": "retranslation", "shadow_menus": true}})");
    expect(read.problems.empty() && read.settings.text.font == TextFont::classic, "a named choice");
    expect(read.settings.text.language == TextLanguage::retranslation, "a language");
    expect(read.settings.text.shadow_menus && !read.settings.text.shadow_pictures, "one shadow");
    const SettingsRead odd = settings_parse(R"({"text": {"font": "gothic"}})");
    expect(odd.problems.size() == 1 && odd.settings.text.font == TextFont::modern, "not one of the names");
}

void whole_numbers() {
    expect(settings_parse(R"({"display": {"resolution_scale": 3}})").settings.display.resolution_scale == 3,
           "a whole number is read");
    const SettingsRead half = settings_parse(R"({"display": {"resolution_scale": 2.5}})");
    expect(half.problems.size() == 1 && half.settings.display.resolution_scale == 4, "a fraction keeps the default");
    expect(settings_parse(R"({"display": {"resolution_scale": 9}})").problems.size() == 1, "past 8: a problem");
    expect(settings_parse(R"({"gameplay": {"reload_slot": 4}})").settings.death_reload.slot != 4, "no fourth slot");
    expect(settings_parse("{}").settings.conversation.fade_vblanks == 1, "a message fades as the game has it");
    expect(settings_parse(R"({"gameplay": {"message_fade": 4}})").settings.conversation.fade_vblanks == 4,
           "or up to 4 times as long");
    expect(settings_parse(R"({"gameplay": {"message_fade": 0}})").problems.size() == 1, "never no time at all");
}

void aspects() {
    const SettingsRead plain = settings_parse(R"({"graphics": {"mipmaps": false, "ambient_occlusion": "high", "fog": "corners", "anisotropy": 4}})");
    expect(plain.problems.empty() && !plain.settings.graphics.mipmaps && plain.settings.graphics.anisotropy == 4 &&
               plain.settings.graphics.ambient_occlusion == AmbientOcclusion::high &&
               plain.settings.graphics.fog == FogMeasure::corners && plain.settings.graphics.perspective,
           "graphics options, the rest at their defaults");
    expect(plain.settings.graphics.enhancement_distance == 0, "enhanced everywhere by default");
    const SettingsRead near = settings_parse(R"({"graphics": {"enhancement_distance": 8}})");
    expect(near.problems.empty() && near.settings.graphics.enhancement_distance == 8, "an enhancement distance is read");
    expect(settings_parse(R"({"graphics": {"enhancement_distance": -1}})").problems.size() == 1, "a negative one: a problem");
    expect(settings_parse(R"({"display": {"aspect": "16:9"}})").settings.display.margin_columns == 53, "16:9: 53 a side");
    expect(settings_parse(R"({"display": {"aspect": "4:3"}})").settings.display.margin_columns == 0, "4:3: no margin");
    const SettingsRead odd = settings_parse(R"({"display": {"aspect": "5:4"}})");
    expect(odd.problems.size() == 1 && odd.settings.display.margin_columns == 53, "unknown aspect: the default, 16:9");
}

void sound_choices() {
    const Settings defaults = settings_parse("{}").settings;
    expect(defaults.sound.interpolation == Interpolation::sinc && defaults.sound.reverb == ReverbMode::enhanced,
           "sound: sinc and enhanced by default, as main");
    const SettingsRead read = settings_parse(R"({"sound": {"interpolation": "gaussian", "reverb": "original"}})");
    expect(read.problems.empty() && read.settings.sound.interpolation == Interpolation::gaussian &&
               read.settings.sound.reverb == ReverbMode::legacy,
           "sound: main's originals");
    expect(settings_parse(R"({"sound": {"reverb": "hardware", "volume": 0.25}})").settings.sound.volume == 0.25f,
           "sound: the volume");
    expect(defaults.sound.volume == 1 && !defaults.sound.muted, "sound: full volume by default");
    const Settings apart = settings_parse(R"({"sound": {"muted": true, "game_volume": 0.5, "movie_volume": 2}})").settings;
    expect(apart.sound.muted && apart.sound.game_volume == 0.5f && apart.sound.movie_volume == 1,
           "sound: mute, and a volume out of range left at the default");
    expect(defaults.sound.positional == PositionalMode::headphones, "sound: headphones by default");
    expect(settings_parse(R"({"sound": {"positional": "speakers"}})").settings.sound.positional == PositionalMode::speakers,
           "sound: speakers");
    const SettingsRead odd = settings_parse(R"({"sound": {"interpolation": "best", "reverb": 1}})");
    expect(odd.problems.size() == 2 && odd.settings.sound.reverb == ReverbMode::enhanced,
           "sound: unknown choices are problems");
}

void keys() {
    const SettingsRead read = settings_parse(R"({"controls": {"keys": {"cross": ["F", "Space"], "jump": ["J"],
        "circle": "Escape"}}})");
    expect(read.problems.size() == 2, "an unknown button and a bare string are problems");
    expect(read.settings.keys.size() == 1 && read.settings.keys.at("cross").size() == 2, "cross's two keys");
}

void not_json() {
    expect(settings_parse("{not json").problems.size() == 1, "malformed: one problem");
    expect(settings_parse("[1, 2]").problems.size() == 1, "an array: one problem");
}

// A settings.json in a folder of its own, gone with it.
class ScratchFile {
public:
    ScratchFile() : folder_(std::filesystem::temp_directory_path() / ("kf2_settings_" + std::to_string(getpid()))) {
        std::filesystem::create_directories(folder_);
    }
    ~ScratchFile() {
        std::error_code ignored;
        std::filesystem::remove_all(folder_, ignored);
    }
    ScratchFile(const ScratchFile &) = delete;
    ScratchFile &operator=(const ScratchFile &) = delete;

    std::string path() const { return (folder_ / "settings.json").string(); }
    void write(const std::string &text) const { std::ofstream(path(), std::ios::binary) << text; }
    // Without its spaces, so layout does not matter.
    std::string read(const std::string &suffix = "") const {
        std::ifstream file(path() + suffix, std::ios::binary);
        std::ostringstream text;
        text << file.rdbuf();
        std::string packed = text.str();
        std::erase_if(packed, [](char c) { return c == ' ' || c == '\n' || c == '\t'; });
        return packed;
    }
    bool exists(const std::string &suffix = "") const { return std::filesystem::exists(path() + suffix); }

private:
    std::filesystem::path folder_;
};

int applied_scale = 0;
void note_applied(const Settings &settings) { applied_scale = settings.display.resolution_scale; }

void with_scale(int scale) {
    Settings wanted = settings();
    wanted.display.resolution_scale = scale;
    settings_try(wanted);
}

void edits_touch_only_their_keys() {
    const SettingEdit edits[] = {{"a.b", "2"}, {"new.group.key", "\"x\""}, {"gone.only", std::nullopt}};
    const auto text = settings_text_edited(R"({"z":[1,{"y":null}],"a":{"c":1.5,"b":1},"gone":{"only":1}})", edits);
    expect(text.has_value(), "edits of an object");
    std::string packed = text.value_or("");
    std::erase_if(packed, [](char c) { return c == ' ' || c == '\n' || c == '\t'; });
    expect(packed == R"({"z":[1,{"y":null}],"a":{"c":1.5,"b":2},"new":{"group":{"key":"x"}}})",
           "other keys, their order and their values stay; an emptied group goes");
    expect(!settings_text_edited("[1]", edits), "not an object: nothing");
    const SettingEdit bad[] = {{"a", "nonsense"}};
    expect(!settings_text_edited("{}", bad), "a value that is not JSON: nothing");
}

void trying_writes_nothing() {
    const ScratchFile file;
    expect(settings_load(file.path()).empty(), "no file: no problems");
    settings_on_change(note_applied);
    with_scale(6);
    expect(settings().display.resolution_scale == 6 && applied_scale == 6, "a try is live");
    expect(settings_unsaved(), "and unsaved");
    expect(!file.exists(), "and not written");
    settings_put_back();
    expect(applied_scale == 4 && !settings_unsaved(), "put back");
    expect(!settings_keep() && !file.exists(), "nothing changed: nothing written");
    settings_on_change(nullptr);
}

void keeping_writes_what_changed() {
    const ScratchFile file;
    file.write(R"({"mine": "kept", "display": {"true_color": false, "note": 1}, "gameplay": {"enemy_turn": 1.1}})");
    expect(settings_load(file.path()).empty(), "a good file");
    with_scale(2);
    expect(!settings_keep(), "saved");
    expect(!settings_unsaved(), "nothing left to save");
    expect(file.read() ==
               R"({"mine":"kept","display":{"true_color":false,"note":1,"resolution_scale":2},"gameplay":{"enemy_turn":1.1}})",
           "only the changed key is written");
    with_scale(4);
    expect(!settings_keep(), "saved again");
    expect(file.read() == R"({"mine":"kept","display":{"true_color":false,"note":1},"gameplay":{"enemy_turn":1.1}})",
           "a default is no key");
    expect(!file.exists(".tmp"), "no temporary file left");
}

void every_kind_reads_back() {
    const ScratchFile file;
    expect(settings_load(file.path()).empty(), "no file");
    Settings wanted = settings();
    wanted.enemy_turn.multiplier = 1.25f;
    wanted.analog.turn_sensitivity = 0.7f;
    wanted.analog.mode = StickMode::tank;
    wanted.display.margin_columns = 32;
    wanted.death_reload.enabled = false;
    wanted.death_reload.slot = 2;
    wanted.cursor_memory.magic = false;
    wanted.conversation.keep_pose = false;
    wanted.map_key = "F5";
    wanted.sound = {Interpolation::gaussian, ReverbMode::legacy, PositionalMode::speakers, 0.25f};
    wanted.text.font = TextFont::classic;
    wanted.keys["cross"] = {"F", "\\"};
    settings_try(wanted);
    expect(!settings_keep(), "saved");
    expect(settings_load(file.path()).empty(), "every value written is one that can be read");
    const Settings &read = settings();
    expect(read.enemy_turn.multiplier == 1.25f && read.analog.turn_sensitivity == 0.7f, "numbers");
    expect(read.analog.mode == StickMode::tank && read.display.margin_columns == 32, "choices");
    expect(read.text.font == TextFont::classic, "a named choice");
    expect(read.death_reload.slot == 2 && !read.cursor_memory.magic && !read.conversation.keep_pose, "their parts");
    expect(!read.death_reload.enabled && read.map_key == "F5", "a toggle and a name");
    expect(read.keys == wanted.keys, "a list of names");
    expect(read.sound.interpolation == Interpolation::gaussian && read.sound.reverb == ReverbMode::legacy &&
               read.sound.positional == PositionalMode::speakers && read.sound.volume == 0.25f,
           "the sound's choices");
    wanted.keys.clear();
    settings_try(wanted);
    expect(!settings_keep() && settings_parse(file.read()).settings.keys.empty(), "a list taken away");
}

void a_change_outside_a_page() {
    const ScratchFile file;
    expect(settings_load(file.path()).empty(), "no file");
    with_scale(8);
    expect(!settings_change([](Settings &s) { s.display.true_color = false; }), "changed");
    expect(file.read() == R"({"display":{"true_color":false}})", "saved without what a page is trying");
    expect(settings().display.resolution_scale == 8 && settings_unsaved(), "which stays live and unsaved");
    settings_put_back();
    expect(!settings().display.true_color, "and putting that back leaves the change");
}

void a_change_by_key() {
    const ScratchFile file;
    expect(settings_load(file.path()).empty(), "no file");
    expect(!settings_change_key("display.aspect", "\"21:9\""), "a choice by key");
    expect(settings().display.margin_columns == 120 && file.read() == R"({"display":{"aspect":"21:9"}})",
           "live and saved");
    expect(settings_change_key("display.aspect", "\"5:4\"").has_value(), "a value it cannot take");
    expect(settings_change_key("display.nothing", "1").has_value(), "a key it does not have");
    expect(settings_change_key("display.true_color", "tru").has_value(), "not JSON");
    expect(settings().display.margin_columns == 120, "refused changes change nothing");
}

void a_broken_file_is_kept_aside() {
    const ScratchFile file;
    file.write("{\"display\": {");
    expect(settings_load(file.path()).size() == 1, "one problem");
    with_scale(3);
    expect(!settings_keep(), "saved");
    expect(file.read() == R"({"display":{"resolution_scale":3}})", "a new file");
    expect(file.read(".broken") == "{\"display\":{", "the old one kept");
}

void a_file_that_cannot_be_written() {
    const ScratchFile file;
    const std::string inside_a_file = file.path() + "/settings.json";
    file.write("{}");
    expect(settings_load(inside_a_file).empty(), "no such file");
    with_scale(3);
    expect(settings_keep().has_value(), "a reason");
    expect(settings_unsaved() && settings().display.resolution_scale == 3, "live and still unsaved");
}
} // namespace

int main() {
    empty_object_is_the_defaults();
    reads_each_kind();
    bad_values_keep_defaults();
    whole_numbers();
    text_options();
    aspects();
    sound_choices();
    keys();
    not_json();
    edits_touch_only_their_keys();
    trying_writes_nothing();
    keeping_writes_what_changed();
    every_kind_reads_back();
    a_change_outside_a_page();
    a_change_by_key();
    a_broken_file_is_kept_aside();
    a_file_that_cannot_be_written();
    if (failures == 0)
        std::printf("settings: all passed\n");
    return failures == 0 ? 0 : 1;
}
