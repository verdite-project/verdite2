// What the first run's setup asks and writes (port/src/interface/setup_spec.h),
// and its pages as a list of rows (setup_list.h).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "setup_list.h"
#include "setup_spec.h"

#include <doctest/doctest.h>

#include <memory>

using namespace kf;
using verdite::MenuInput;
using verdite::SetupGroup;
using verdite::SetupStep;

namespace {
constexpr SetupMonitor wide_monitor{2560, 1440, 143.97f};

struct Player {
    Settings settings;
    int seen = 0;
};

// A setup over a player's settings, walked through as the window does.
class Walk final : public verdite::SetupScreen {
public:
    Walk(Player &player, SetupRun kind, std::optional<SetupMonitor> monitor)
        : spec_(setup_spec(player.settings, kind, monitor)),
          table_(
              setup_option_pages({[&player]() -> const Settings & { return player.settings; },
                                  [&player](const std::function<void(Settings &)> &change) { change(player.settings); },
                                  {},
                                  {},
                                  {},
                                  {}})),
          setup(spec_, table_, ~verdite::PlatformFeatures{0}, [&player](int version) { player.seen = version; }) {
        setup.start(*this);
    }
    void show(const verdite::SetupPageView &view) override { list.show(view); }
    void close() override { closed = true; }
    void to_summary() {
        while (setup.view().step == SetupStep::Page)
            setup.next();
    }
    void take(const char *preset) {
        REQUIRE(setup.choose_preset(preset));
        to_summary();
        REQUIRE(setup.finish());
    }

private:
    verdite::SetupSpec spec_;
    verdite::OptionTable table_;

public:
    verdite::Setup setup;
    SetupList list{setup};
    bool closed = false;
};
} // namespace

TEST_CASE("every value a page writes is one its option can take") {
    Player player;
    const verdite::SetupSpec spec = setup_spec(player.settings, SetupRun::first, wide_monitor);
    const verdite::OptionTable table(setup_option_pages(
        {[&player]() -> const Settings & { return player.settings; }, [](const auto &) {}, {}, {}, {}, {}}));
    const auto check = [&table](const verdite::SetupValue &value) {
        CAPTURE(value.option);
        const auto stored = table.check(value.option, value.value);
        REQUIRE(stored);
        CHECK(*stored == value.value);
    };
    for (const verdite::SetupPreset &preset : spec.presets)
        for (const verdite::SetupValue &value : preset.values)
            check(value);
    for (const verdite::SetupPage &page : spec.pages)
        for (const verdite::SetupItem &item : page.items) {
            const auto *group = std::get_if<SetupGroup>(&item);
            if (!group) {
                CHECK(table.find(std::get<verdite::SetupOptionItem>(item).option));
                continue;
            }
            for (const char *tier : {"original", "original++", "modern"})
                CHECK(std::ranges::count_if(group->choices, [tier](const verdite::SetupChoice &choice) {
                          return std::ranges::find(choice.tiers, tier) != choice.tiers.end();
                      }) == 1);
            for (const verdite::SetupChoice &choice : group->choices) {
                std::ranges::for_each(choice.values, check);
                std::ranges::for_each(choice.suggests, check);
            }
        }
}

TEST_CASE("Original is the console's picture, sound and controls, whatever was set") {
    Player player;
    Walk(player, SetupRun::first, wide_monitor).take("original");
    const Settings &s = player.settings;
    CHECK(s.display.resolution_scale == 1);
    CHECK(s.display.margin_columns == 0);
    CHECK(s.display.frame_rate == DisplayOptions::original_frame_rate);
    CHECK(s.display.dither);
    CHECK_FALSE(s.graphics.perspective);
    CHECK_FALSE(s.graphics.depth_buffer); // though its row needs the perspective just turned off
    CHECK_FALSE(s.graphics.glowing_spells);
    CHECK(s.graphics.anisotropy == 1);
    CHECK_FALSE(s.graphics.mipmaps);
    CHECK(s.sound.positional == PositionalMode::original);
    CHECK_FALSE(s.analog.enabled);
    CHECK(s.analog.mode == StickMode::tank);
    CHECK_FALSE(s.gear_compare.enabled);
    CHECK_FALSE(s.death_reload.enabled);
    CHECK(player.seen == setup_version);
}

TEST_CASE("Modern after Original turns everything back on") {
    Player player;
    Walk(player, SetupRun::first, wide_monitor).take("original");
    Walk(player, SetupRun::again, wide_monitor).take("modern");
    const Settings &s = player.settings;
    CHECK(s.graphics.perspective);
    CHECK(s.graphics.depth_buffer);
    CHECK(s.graphics.mipmaps);
    CHECK(s.graphics.glowing_spells);
    CHECK(s.display.true_color);
    CHECK_FALSE(s.display.dither);
    CHECK(s.graphics.render_distance == 15);
    CHECK(s.analog.enabled);
    CHECK(s.analog.look_acceleration);
    CHECK(s.enemy_turn.multiplier == 2.25f);
    CHECK(s.shortcuts.enabled);
    CHECK(s.display.resolution_scale == 1); // not a first run: the display stays as set
}

TEST_CASE("the turning page follows the Gameplay page's style") {
    Player player;
    Walk walk(player, SetupRun::first, wide_monitor);
    REQUIRE(walk.setup.choose_preset("modern"));
    while (walk.setup.view().spec_page->id != "gameplay")
        REQUIRE(walk.setup.next());
    REQUIRE(walk.setup.choose_page_tier("original"));
    walk.to_summary();
    REQUIRE(walk.setup.finish());
    CHECK(player.settings.analog.mode == StickMode::tank);
    CHECK_FALSE(player.settings.analog.look_acceleration);
    CHECK(player.settings.enemy_turn.multiplier == 1);
    CHECK(player.settings.analog.enabled); // the Controls page's, as it was
}

TEST_CASE("a first run starts from the monitor, unless the display was already set") {
    Player fresh;
    Walk(fresh, SetupRun::first, wide_monitor).take("modern");
    CHECK(fresh.settings.display.resolution_scale == 6);
    CHECK(fresh.settings.display.margin_columns == 53);
    CHECK(fresh.settings.display.frame_rate == 144);

    Player set;
    set.settings.display.frame_rate = 90;
    Walk(set, SetupRun::first, wide_monitor).take("modern");
    CHECK(set.settings.display.frame_rate == 90);
    CHECK(set.settings.display.resolution_scale == 4);

    Player unknown;
    Walk(unknown, SetupRun::first, std::nullopt).take("custom");
    CHECK(unknown.settings.display.resolution_scale == 4);

    Player no_rate;
    Walk(no_rate, SetupRun::first, SetupMonitor{1920, 1080, 0}).take("modern");
    CHECK(no_rate.settings.display.frame_rate == 60);

    Player ultrawide;
    Walk(ultrawide, SetupRun::first, SetupMonitor{3440, 1440, 59.95f}).take("original++");
    CHECK(ultrawide.settings.display.margin_columns == 120);
    CHECK(ultrawide.settings.display.frame_rate == 60);
}

TEST_CASE("Skip sets nothing and is not asked again") {
    Player player;
    player.settings.graphics.waves = false;
    Walk walk(player, SetupRun::first, wide_monitor);
    walk.setup.choose_preset("modern");
    walk.setup.skip();
    CHECK(walk.closed);
    CHECK_FALSE(player.settings.graphics.waves);
    CHECK(player.settings.display.resolution_scale == 4);
    CHECK(player.seen == setup_version);
}

TEST_CASE("the controls suggest an enemy turn speed the player can change") {
    Player player;
    Walk walk(player, SetupRun::first, wide_monitor);
    walk.setup.choose_preset("original");
    while (walk.setup.view().spec_page->id != "turning")
        walk.setup.next();
    REQUIRE(walk.setup.choose("turning", 2));
    REQUIRE(walk.setup.set_option("gameplay.enemy_turn", 3.0));
    CHECK(std::get<verdite::SetupGroupView>(walk.setup.view().items[0]).chosen == 2);
    walk.to_summary();
    walk.setup.finish();
    CHECK(player.settings.enemy_turn.multiplier == 3.0f);
    CHECK(player.settings.analog.look_acceleration);
}

TEST_CASE("the list walks the setup by its rows") {
    Player player;
    Walk walk(player, SetupRun::first, wide_monitor);
    verdite::MenuModel model(walk.list);
    model.open_at(0);
    CHECK(walk.list.showing(model.row()) == "Welcome > Modern (recommended)");
    CHECK(walk.list.rows_rml(model).find("1440p / 16:9 / 144 fps") != std::string::npos);
    model.press(MenuInput::Confirm);
    model.open_at(0);
    CHECK(walk.list.showing(model.row()) == "Display > Display mode = Fullscreen");
    CHECK(walk.list.steps_rml() == "<p>Step 1 of 6</p>");
    model.press(MenuInput::Down);
    model.press(MenuInput::Left);
    CHECK(walk.list.showing(model.row()) == "Display > Render scale = 5x (1200p)");
    walk.setup.next();
    model.open_at(0);
    CHECK(walk.list.showing(model.row()) == "Controls > Set everything to = Modern");
    model.press(MenuInput::Left);
    CHECK(walk.list.showing(model.row()) == "Controls > Set everything to = Balanced");
    CHECK(player.settings.display.resolution_scale == 4); // nothing is set before Finish
}
