// What the settings window shows and changes
// (port/src/interface/settings_options.h, kf/platform/binding_rows.h).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "settings_options.h"

#include <kf/platform/binding_rows.h>

#include <doctest/doctest.h>

#include <set>

using namespace kf;
using verdite::OptionKind;
using verdite::OptionRow;
using verdite::OptionValue;
using Names = std::vector<std::string>;

namespace {
struct Fixture {
    Settings settings;
    std::vector<int> loaded;
    std::vector<verdite::OptionPage> pages =
        settings_option_pages({[this]() -> const Settings & { return settings; },
                               [this](const std::function<void(Settings &)> &change) { change(settings); },
                               [] {},
                               [this](verdite::StatePlace place) { loaded.push_back(place.number); },
                               Names(10, "empty"),
                               {{{verdite::StatePlace::Kind::history, 7}, "area 2"}}});
    template <class Visit> void each_row(Visit visit) {
        for (const auto &page : pages)
            for (const auto &section : page.sections)
                for (const OptionRow &row : section.rows)
                    visit(row);
    }
};
const BindingRow &row_of(std::string_view id) {
    const BindingRow *row = binding_row(id);
    REQUIRE(row);
    return *row;
}
// Another value the row can take.
OptionValue another(const OptionRow &row) {
    const OptionValue now = row.get();
    if (row.kind == OptionKind::Toggle)
        return !std::get<bool>(now);
    if (row.kind == OptionKind::Number)
        return std::get<double>(now) == row.max ? row.min : row.max;
    return row.choices.front().value == now ? row.choices.back().value : row.choices.front().value;
}
} // namespace

TEST_CASE("every row has its own id and changes what it shows") {
    Fixture window;
    std::set<std::string> ids;
    window.each_row([&](const OptionRow &row) {
        CAPTURE(row.id);
        CHECK(ids.insert(row.id).second);
        CHECK(!row.label.empty());
        if (row.kind == OptionKind::Action || row.kind == OptionKind::Status)
            return;
        CHECK(!row.help.empty());
        const OptionValue before = row.get();
        const OptionValue wanted = another(row);
        row.set(wanted);
        if (row.kind == OptionKind::Number)
            CHECK(std::get<double>(row.get()) == doctest::Approx(std::get<double>(wanted)));
        else
            CHECK(row.get() == wanted);
        row.set(before); // a language can hold another row's value
    });
}

TEST_CASE("a row's id is its key in settings.json, and its range the file's") {
    Fixture window;
    window.each_row([](const OptionRow &row) {
        if (row.kind != OptionKind::Toggle && row.kind != OptionKind::Number)
            return;
        CAPTURE(row.id);
        if (row.kind == OptionKind::Toggle) {
            CHECK(!settings_change_key(row.id, "true"));
            return;
        }
        const double scale = row.id.starts_with("controls.mouse.") ? MouseLookOptions{}.turn_per_pixel : 1;
        CHECK(!settings_change_key(row.id, std::to_string(row.min * scale)));
        CHECK(!settings_change_key(row.id, std::to_string(row.max * scale)));
    });
}

TEST_CASE("a choice's value now is one of its choices") {
    Fixture window;
    window.each_row([](const OptionRow &row) {
        if (row.kind != OptionKind::Choice)
            return;
        CAPTURE(row.id);
        CHECK(std::ranges::find(row.choices, row.get(), &verdite::OptionChoice::value) != row.choices.end());
    });
}

TEST_CASE("an earlier save's row loads it") {
    Fixture window;
    window.each_row([](const OptionRow &row) {
        if (row.id == "state.earlier.7")
            row.run();
    });
    CHECK(window.loaded == std::vector<int>{7});
}

TEST_CASE("a control goes into a slot, and leaves where it was") {
    Settings s;
    const BindingRow &use = row_of("controls.keys.cross"), &attack = row_of("controls.keys.square");
    REQUIRE(bound_controls(s, use) == Names{"F", "Mouse Middle"});
    bind_control(s, use, 0, "Space");
    CHECK(bound_controls(s, use) == Names{"Space", "Mouse Middle"});
    CHECK(bound_controls(s, attack) == Names{"Mouse Left"});
    bind_control(s, use, 9, "E");
    CHECK(bound_controls(s, use) == Names{"Space", "Mouse Middle", "E"});
    bind_control(s, use, 9, "G"); // full
    CHECK(bound_controls(s, use).size() == binding_slots);
    bind_control(s, use, 2, "Space"); // had it already
    CHECK(bound_controls(s, use) == Names{"Mouse Middle", "Space"});
}

TEST_CASE("a row emptied stays empty until the defaults are asked for") {
    Settings s;
    const BindingRow &cast = row_of("controls.keys.triangle");
    unbind_control(s, cast, 5);
    CHECK(bound_controls(s, cast).size() == 2);
    unbind_control(s, cast, 0);
    unbind_control(s, cast, 0);
    CHECK(bound_controls(s, cast).empty());
    reset_bindings(s, BindingList::keys);
    CHECK(bound_controls(s, cast) == Names{"Q", "Mouse Right"});
}

TEST_CASE("the map's key and the pad buttons' keys are one keyboard; shortcuts "
          "and the gamepad are apart") {
    Settings s;
    const BindingRow &map = row_of("controls.map_key"), &use = row_of("controls.keys.cross");
    bind_control(s, use, 0, "M");
    CHECK(bound_controls(s, map).empty());
    bind_control(s, map, 0, "F");
    CHECK(s.map_key == "F");
    bind_control(s, row_of("controls.shortcut_keys.weapon"), 0, "3");
    CHECK(bound_controls(s, row_of("controls.shortcut_keys.next")).empty());
    CHECK(bound_controls(s, use) == Names{"M", "Mouse Middle"});
    bind_control(s, row_of("controls.buttons.cross"), 0, "b");
    CHECK(bound_controls(s, row_of("controls.buttons.cross")) == Names{"b"});
    CHECK(bound_controls(s, row_of("controls.buttons.circle")).empty());
    CHECK(!binding_row("controls.keys.jump"));
}

TEST_CASE("the gamepad is one that is plugged in, the first found, or the chosen one while it is unplugged") {
    Settings settings;
    const auto row_now = [&settings] {
        SettingsAccess access;
        access.now = [&settings]() -> const Settings & { return settings; };
        access.change = [&settings](const std::function<void(Settings &)> &change) { change(settings); };
        access.gamepads = {{"030a", "DualSense"}, {"030a", "DualSense"}, {"0501", "Pro Controller"}};
        const verdite::OptionTable table(settings_option_pages(std::move(access)));
        const OptionRow *row = table.find("controls.gamepad");
        REQUIRE(row);
        return *row;
    };
    const auto labels = [](const OptionRow &row) {
        Names names;
        for (const verdite::OptionChoice &choice : row.choices)
            names.push_back(choice.label);
        return names;
    };
    CHECK(labels(row_now()) == Names{"Automatic", "DualSense", "Pro Controller"});
    row_now().set(OptionValue(std::string("0501")));
    CHECK(settings.gamepad == "0501");
    settings.gamepad = "gone";
    CHECK(labels(row_now()).back() == "Not connected");
    CHECK(row_now().get() == OptionValue(std::string("gone")));
}
