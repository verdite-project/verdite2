// Unit tests for the settings page's rows and pages (port/include/kf/platform/settings_rows.h).
#include <kf/platform/menu_font.h>
#include <kf/platform/settings_rows.h>
#include <kf/text/japanese_font.h>
#include <kf/text/japanese_words.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <string_view>

using namespace kf;

namespace {
int failures = 0;

void expect(bool condition, const std::string &what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what.c_str());
    ++failures;
}

bool drawable(std::string_view text, std::size_t room) {
    return !text.empty() && text.size() <= room &&
           std::ranges::all_of(text, [](char c) { return kf_menu_glyph(c) != KF_MENU_GLYPH_NONE; });
}

const SettingsRow &row_labelled(std::string_view label) {
    const auto rows = settings_rows();
    const auto at = std::ranges::find_if(rows, [&](const SettingsRow &row) { return label == row.label; });
    if (at == rows.end()) {
        expect(false, "a row " + std::string(label));
        return rows.front();
    }
    return *at;
}

// A Japanese run has a word for all of it, in letters its font has.
bool has_japanese(std::string_view text) {
    const auto words = text::japanese_words(std::u16string(text.begin(), text.end()));
    return words && text::japanese_codes(*words);
}

// A mistake in the table: what a row's author would otherwise see only on the screen.
void every_row_is_sound() {
    std::array<std::size_t, static_cast<std::size_t>(SettingsTopic::count)> on_page{};
    for (const SettingsRow &row : settings_rows()) {
        const std::string label = row.label;
        expect(drawable(label, settings_label_chars), label + ": the label fits the box and the font");
        expect(has_japanese(label), label + ": the label in Japanese");
        ++on_page[static_cast<std::size_t>(row.topic)];
        if (row.window)
            continue;
        expect(std::ranges::is_sorted(row.steps) && row.steps.size() > 1, label + ": ascending steps");
        for (const double step : row.steps) {
            Settings changed;
            row.set(changed, step);
            expect(std::abs(row.get(changed) - step) < 1e-4, label + ": reads back the step it set");
            expect(drawable(row.text(step), settings_value_chars), label + ": the value fits and is in the font");
            expect(has_japanese(row.text(step)), label + ": the value in Japanese");
        }
        const Settings defaults;
        if (label == "WATER") // main's defaults are none of its looks: no murk
            continue;
        const double value = row.get(defaults);
        expect(std::ranges::any_of(row.steps, [&](double step) { return std::abs(step - value) < 1e-4; }),
               label + ": the default is a step");
    }
    expect(std::ranges::max(on_page) <= settings_page_rows, "every page fits the screen");
}

void the_values_read_as_on_main() {
    expect(row_labelled("RESOLUTION").text(4) == "960P", "RESOLUTION 960P");
    expect(row_labelled("TEXTURE FILTER").text(row_labelled("TEXTURE FILTER").get(Settings{})) == "16X", "16X");
    expect(row_labelled("FRAME RATE").text(row_labelled("FRAME RATE").get(Settings{})) == "60", "60");
    Settings fastest;
    row_labelled("FRAME RATE").set(fastest, 1001);
    expect(fastest.display.frame_rate == DisplayOptions::uncapped_frame_rate, "the last step has no limit");
    expect(row_labelled("FRAME RATE").text(row_labelled("FRAME RATE").get(fastest)) == "UNCAPPED", "UNCAPPED");
    expect(row_labelled("TEXTURE FILTER").text(1) == "TRILINEAR", "the mipmaps alone");
    expect(row_labelled("AMB. OCCLUSION").text(row_labelled("AMB. OCCLUSION").get(Settings{})) == "MEDIUM", "MEDIUM");
    expect(row_labelled("SHADING").text(row_labelled("SHADING").get(Settings{})) == "SMOOTH", "SMOOTH");
    expect(row_labelled("FOG").text(row_labelled("FOG").get(Settings{})) == "DISTANCE", "DISTANCE");
    expect(row_labelled("ASPECT").text(53) == "16/9", "ASPECT 16/9");
    expect(row_labelled("ENEMY TURN").text(1) == "ORIGINAL", "ENEMY TURN ORIGINAL");
    expect(row_labelled("ENEMY TURN").text(1.25) == "X1.25", "ENEMY TURN X1.25");
    expect(row_labelled("ENEMY TURN").text(2) == "X2", "ENEMY TURN X2");
    expect(row_labelled("MOUSE SENS").get(Settings{}) == 1, "the mouse starts at X1");
}

void steps() {
    const SettingsRow &row = row_labelled("STICK SENS");
    expect(settings_next_step(row, 1, StepDirection::forward) == 1.25, "on");
    expect(settings_next_step(row, 3, StepDirection::forward) == 0.5, "round the end");
    expect(settings_next_step(row, 0.5, StepDirection::back) == 3, "and the start");
    expect(settings_next_step(row, 1.1, StepDirection::forward) == 1.25, "off the steps: the next above");
    expect(settings_next_step(row, 1.1, StepDirection::back) == 1, "or below");
    expect(settings_next_step(row, 9, StepDirection::forward) == 0.5, "past the last: round");
}

void pairs_set_apart() {
    Settings apart;
    apart.analog.turn_sensitivity = 2;
    const SettingsRow &stick = row_labelled("STICK SENS");
    expect(stick.text(stick.get(apart)) == "CUSTOM", "two sensitivities");
    stick.set(apart, settings_next_step(stick, stick.get(apart), StepDirection::forward));
    expect(apart.analog.turn_sensitivity == 0.5f && apart.analog.pitch_sensitivity == 0.5f, "a step sets both");
    const SettingsRow &water = row_labelled("WATER");
    expect(water.text(water.get(apart)) == "CUSTOM", "waves and reflections, no murk");
    water.set(apart, settings_next_step(water, water.get(apart), StepDirection::forward));
    expect(apart.graphics.waves && apart.graphics.murk && !apart.graphics.reflections, "Right: enhanced");
    apart.item_turn.gyro = false;
    const SettingsRow &gyro = row_labelled("GYRO");
    expect(gyro.text(gyro.get(apart)) == "CUSTOM", "two gyro switches");
    expect(settings_next_step(gyro, gyro.get(apart), StepDirection::back) == 0, "Left: off");
    expect(settings_next_step(gyro, gyro.get(apart), StepDirection::forward) == 1, "Right: on");
}

void windowed_keeps_how_the_screen_was_covered() {
    Settings s;
    const SettingsRow &row = row_labelled("DISPLAY");
    row.set(s, 2);
    expect(s.display.fullscreen && s.display.borderless, "BORDERLESS");
    row.set(s, 0);
    expect(!s.display.fullscreen && s.display.borderless, "WINDOWED leaves borderless for F11");
    expect(row.text(row.get(s)) == "WINDOWED", "and reads as WINDOWED");
    row.set(s, 1);
    expect(s.display.fullscreen && !s.display.borderless, "FULLSCREEN");
}

void moving_about() {
    SettingsPages pages(settings_rows());
    pages.open();
    expect(pages.title().starts_with("DISPLAY 1/"), "the first page's title");
    const std::size_t count = pages.rows().size();
    pages.move_row(-1);
    expect(pages.selected() == count - 1, "Up from the first row: the last");
    pages.move_row(1);
    expect(pages.selected() == 0, "and back");
    pages.select_row(count);
    expect(pages.selected() == 0, "a row that is not there is not selected");
    pages.select_row(1);
    pages.move_topic(-1);
    expect(pages.selected() == 0 && !pages.title().starts_with("DISPLAY"), "another page, its first row");
    pages.select_row(1);
    const std::string kept = pages.title();
    pages.open();
    expect(pages.title() == kept && pages.selected() == 0, "opened again: the same page, the first row");
}

void stepping_is_live_and_unsaved() {
    static_cast<void>(settings_load("/nonexistent/settings.json"));
    // Two rows of the page's own kind: the second only with the first on.
    static constexpr std::array<double, 2> steps = {0, 1};
    static const std::array rows = {
        SettingsRow{SettingsTopic::sound, "A", steps, [](double) -> std::string { return "A"; },
                    [](const Settings &s) -> double { return s.cursor_memory.enabled; },
                    [](Settings &s, double value) { s.cursor_memory.enabled = value != 0; }},
        SettingsRow{SettingsTopic::sound, "B", steps, [](double) -> std::string { return "B"; },
                    [](const Settings &s) -> double { return s.conversation.enabled; },
                    [](Settings &s, double value) { s.conversation.enabled = value != 0; },
                    [](const Settings &s) { return s.cursor_memory.enabled; }}};
    SettingsPages pages(rows);
    expect(pages.title() == "SOUND 1/1", "pages without rows are not there");
    pages.move_row(1);
    expect(!pages.step(StepDirection::forward) && !settings().conversation.enabled, "a dark row refuses");
    pages.move_row(1);
    expect(pages.step(StepDirection::forward) && settings().cursor_memory.enabled, "live");
    expect(settings_unsaved(), "unsaved");
    expect(pages.step(StepDirection::forward) && !settings_unsaved(), "changed and changed back: nothing to save");
}

void no_rows() {
    SettingsPages pages({});
    pages.open();
    pages.move_row(1);
    pages.move_topic(1);
    expect(pages.rows().empty() && !pages.step(StepDirection::forward) && pages.title().empty(), "an empty table");
}
} // namespace

int main() {
    every_row_is_sound();
    the_values_read_as_on_main();
    steps();
    pairs_set_apart();
    windowed_keeps_how_the_screen_was_covered();
    moving_about();
    stepping_is_live_and_unsaved();
    no_rows();
    if (failures == 0)
        std::printf("settings rows: all passed\n");
    return failures == 0 ? 0 : 1;
}
