// Unit tests for settings.json's reading (port/include/kf/platform/settings.h).
#include <kf/platform/settings.h>

#include <cstdio>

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

void not_json() {
    expect(settings_parse("{not json").problems.size() == 1, "malformed: one problem");
    expect(settings_parse("[1, 2]").problems.size() == 1, "an array: one problem");
}
} // namespace

int main() {
    empty_object_is_the_defaults();
    reads_each_kind();
    bad_values_keep_defaults();
    not_json();
    if (failures == 0)
        std::printf("settings: all passed\n");
    return failures == 0 ? 0 : 1;
}
