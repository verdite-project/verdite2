// The debug panel's pages and controls (port/src/interface/debug_pages.h) over
// the real debug tools, with a small stand-in for the game and the host.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "debug_pages.h"

#include <kf/platform/area_warp.h>
#include <kf/platform/debug_tools.h>
#include <kf/platform/game_bridge.h>
#include <kf/platform/game_hooks.h>
#include <kf/platform/host.h>
#include <kf/platform/interface.h>
#include <kf/platform/settings.h>

#include <doctest/doctest.h>

#include <array>
#include <string>

using namespace kf;

namespace {
struct StandIn {
    bool in_area = true;
    std::array<int, KF_STAT_COUNT> stats{};
    std::array<int, KF_ITEM_COUNT> items{};
    std::array<unsigned char, KF_ITEM_GLYPHS> glyphs{};
    KfDebugPlace place{100, -200, 300, 0, 1024, 0};
    Settings settings;
    int warped_to = -1;
};
StandIn game;

struct Fixture {
    DebugPanelState state;
    Fixture() {
        game = StandIn{};
        game.settings.debug.enabled = true;
        game.stats[KF_STAT_HP] = 50;
        game.stats[KF_STAT_MAX_HP] = 80;
        debug_tools_start(game.settings.debug, "");
    }
    // The player's next update, when what was asked for is done.
    static void update() { kf_hook_player_updated(); }
    std::string page(DebugPage which) const { return debug_page_rml(which, state); }
    void set(std::string_view id, double value) {
        const auto number = debug_number(id, state);
        CHECK(number);
        if (number)
            number->set(value);
        update();
    }
};
bool has(const std::string &text, std::string_view part) { return text.find(part) != std::string::npos; }
} // namespace

namespace kf {
const Settings &settings() { return game.settings; }
std::optional<std::string> settings_change(const std::function<void(Settings &)> &change) {
    change(game.settings);
    debug_tools_set_options(game.settings.debug);
    return std::nullopt;
}
void interface_notice(std::string_view) {}
std::uint64_t host_clock_ns() { return 0; }
bool host_key_down(u32) { return false; }
bool host_pad_button_down(int) { return false; }
RawSticks host_read_sticks() { return {}; }
bool area_warp_request(int region, WarpDone) {
    game.warped_to = region;
    return true;
}
} // namespace kf

extern "C" {
KfGamePlayer kf_game_player(void) {
    KfGamePlayer player{};
    player.in_area = game.in_area;
    player.region = 3;
    player.x = game.place.x, player.y = game.place.y, player.z = game.place.z;
    return player;
}
KfDebugPlace kf_game_debug_place(void) { return game.place; }
void kf_game_debug_put(KfDebugPlace place) { game.place = place; }
int kf_game_debug_snap_to_floor(void) { return 0; }
void kf_game_debug_fly_to(int x, int y, int z) { game.place.x = x, game.place.y = y, game.place.z = z; }
KfDebugView kf_game_debug_view(void) { return {}; }
void kf_game_debug_set_view(KfDebugView) {}
KfDebugSteps kf_game_debug_steps(void) { return {}; }
KfDebugEngine kf_game_debug_engine(void) { return {}; }
int kf_game_debug_player_dead(void) { return 0; }
void kf_game_debug_forget_fatal_fall(void) {}
int kf_game_debug_stat(KfStat stat) { return game.stats.at(static_cast<std::size_t>(stat)); }
void kf_game_debug_set_stat(KfStat stat, int amount) { game.stats.at(static_cast<std::size_t>(stat)) = amount; }
void kf_game_debug_recalculate(void) {}
int kf_game_debug_level_up(int times) { return times; }
int kf_game_debug_item_count(int item) { return game.items.at(static_cast<std::size_t>(item)); }
const unsigned char *kf_game_debug_item_glyphs(int) { return game.glyphs.data(); }
int kf_game_debug_give_item(int item) { return ++game.items.at(static_cast<std::size_t>(item)); }
const char *kf_game_set_item_count(int item, int count) {
    game.items.at(static_cast<std::size_t>(item)) = count;
    return nullptr;
}
}

TEST_CASE("a page without an area says so, but the keys are always there") {
    Fixture f;
    game.in_area = false;
    CHECK(has(f.page(DebugPage::cheats), "No area running"));
    CHECK(has(f.page(DebugPage::state), "No area running"));
    CHECK(has(f.page(DebugPage::keys), "Shift+F2"));
}

TEST_CASE("every switch on the Cheats page turns, and noclip shows its own rows") {
    Fixture f;
    CHECK_FALSE(has(f.page(DebugPage::cheats), "Fast multiplier"));
    CHECK(debug_press("switch", "noclip", f.state));
    CHECK(debug_switch_on(DebugSwitch::noclip));
    CHECK(has(f.page(DebugPage::cheats), "Fast multiplier"));
    CHECK(debug_press("switch", "noclip", f.state));
    CHECK_FALSE(debug_switch_on(DebugSwitch::noclip));
    CHECK_FALSE(debug_press("switch", "no such", f.state));
}

TEST_CASE("every number a page shows can be set, and stays in its range") {
    Fixture f;
    for (const DebugStat &stat : debug_stats())
        CHECK(debug_number("stat." + std::string(stat.key), f.state));
    f.set("stat.max_hp", 321);
    CHECK(game.stats[KF_STAT_MAX_HP] == 321);
    f.set("item.12", 7);
    CHECK(game.items[12] == 7);
    f.set("speed_per_s", 4000);
    CHECK(game.settings.debug.flight.speed_per_s == doctest::Approx(4000));
    f.set("region", 5);
    CHECK(f.state.region == 5);
    CHECK(debug_number("region", f.state).value_or(DebugNumber{}).most == 7);
    CHECK_FALSE(debug_number("item.120", f.state));
    CHECK_FALSE(debug_number("item.-1", f.state));
    CHECK_FALSE(debug_number("item.1x", f.state));
    CHECK_FALSE(debug_number("stat.none", f.state));
}

TEST_CASE("the buttons do what they say") {
    Fixture f;
    CHECK(debug_press("do", "heal", f.state));
    CHECK(debug_press("do", "give.4", f.state));
    f.update();
    CHECK(game.stats[KF_STAT_HP] == 80);
    CHECK(game.items[4] == 1);
    CHECK(debug_press("do", "save.1", f.state));
    f.update();
    REQUIRE(debug_bookmarks()[1]);
    game.place.x = 9000;
    CHECK(debug_press("do", "restore.1", f.state));
    f.update();
    CHECK(game.place.x == 100);
    CHECK(debug_press("do", "clear.1", f.state));
    f.update();
    CHECK_FALSE(debug_bookmarks()[1]);
    CHECK(debug_press("do", "read", f.state));
    CHECK(f.state.z == 300);
    f.state.region = 6;
    CHECK(debug_press("do", "warp", f.state));
    CHECK(game.warped_to == 6);
    for (const char *none : {"save.4", "give.120", "nothing", ""})
        CHECK_FALSE(debug_press("do", none, f.state));
}

TEST_CASE("headings fold, and the number being typed over is a field") {
    Fixture f;
    CHECK(has(f.page(DebugPage::attributes), "Base strength"));
    CHECK(debug_press("fold", "Character", f.state));
    CHECK_FALSE(has(f.page(DebugPage::attributes), "stat.hp"));
    CHECK(debug_press("fold", "Character", f.state));
    f.state.typing = "stat.hp";
    CHECK(has(f.page(DebugPage::attributes), "<input"));
}

TEST_CASE("typed numbers") {
    CHECK(debug_typed_number("321") == 321);
    CHECK(debug_typed_number(" -12800 ") == -12800);
    CHECK(debug_typed_number("0.5") == 0.5);
    for (const char *none : {"", " ", "12a", "a", "nan", "inf", "1 2"})
        CHECK_FALSE(debug_typed_number(none));
}

TEST_CASE("the debug tools turned off take their switches with them") {
    Fixture f;
    debug_set_switch(DebugSwitch::invincible, true);
    game.settings.debug.enabled = false;
    debug_tools_set_options(game.settings.debug);
    CHECK_FALSE(debug_switch_on(DebugSwitch::invincible));
}
