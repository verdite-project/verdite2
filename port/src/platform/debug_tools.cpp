#include <kf/platform/area_warp.h>
#include <kf/platform/debug_tools.h>
#include <kf/platform/game_bridge.h>
#include <kf/platform/game_hooks.h>
#include <kf/platform/host.h>
#include <kf/platform/interface.h>

#include <verdite/agent.h>
#include <verdite/stick.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <sstream>
#include <utility>

namespace kf {
namespace {
constexpr double ns_per_second = 1e9;
constexpr double longest_step_s = 0.1; // across a load or a menu the flight stands still
constexpr verdite::StickShape flight_stick{0.15f, 1.0f};
// The creatures' ranges are 16-bit: past them all, and still a distance the
// 80-tile map could give.
constexpr int across_the_map = 0x20000;
constexpr int most_held = 99; // the game's own limit
constexpr KfStat first_rating = KF_STAT_STR_POWER;

struct DebugState {
    DebugOptions options;
    std::string bookmarks_path; // "" keeps none on disk
    bool bookmarks_read = false; // from bookmarks_path, once the tools are first on
    Bookmarks bookmarks;
    std::array<bool, static_cast<std::size_t>(DebugSwitch::count)> switches{};
    std::vector<std::function<void()>> requests; // run at the player's next update
    std::array<int, KF_STAT_COUNT> held_ratings{};
    std::string status;
    bool film_mode_turned = false; // until the next update's reports are out: it gives no notice

    bool flying = false; // as of the last update
    KfDebugPlace entry{};
    std::uint64_t flown_ns = 0;
    KfDebugPlace flown_to{};
    int region = -1;
    NoclipFlight flight;
    TrailingView trailing_view;
};
DebugState debug;

void report(std::string line) {
    debug.status = std::move(line);
    std::printf("kf2: debug: %s\n", debug.status.c_str());
    verdite::agent_note("{\"debug\":" + verdite::json_quote(debug.status) + "}");
    if (debug.status.empty() || debug.film_mode_turned || debug_switch_on(DebugSwitch::cinematic))
        return;
    std::string notice = debug.status;
    notice.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(notice.front())));
    interface_notice(notice);
}

std::string at_text(const KfDebugPlace &place) {
    return "(" + std::to_string(place.x) + ", " + std::to_string(place.y) + ", " + std::to_string(place.z) + ")";
}

void request(std::function<void()> action) {
    if (debug.options.enabled)
        debug.requests.push_back(std::move(action));
}

// ---- The player's place ----

// The flight goes on from wherever something else put the player.
void resume_flight_here() {
    const KfDebugPlace place = kf_game_debug_place();
    debug.flight.begin({static_cast<double>(place.x), static_cast<double>(place.y), static_cast<double>(place.z)});
    debug.flown_to = place;
    debug.region = kf_game_player().region;
    debug.trailing_view.reset();
}

void put_player(const KfDebugPlace &place) {
    kf_game_debug_put(place);
    resume_flight_here();
}

bool slot_exists(int slot) { return slot >= 0 && slot < bookmark_count; }
std::optional<Bookmark> &bookmark_at(int slot) { return debug.bookmarks[static_cast<std::size_t>(slot)]; }

void write_bookmarks() {
    if (debug.bookmarks_path.empty())
        return;
    std::ofstream file(debug.bookmarks_path, std::ios::binary);
    file << bookmarks_text(debug.bookmarks);
    if (!file.flush())
        std::fprintf(stderr, "kf2: %s: could not be written\n", debug.bookmarks_path.c_str());
}

// ---- Flight ----

double seconds_since_last_flight() {
    const std::uint64_t now = host_clock_ns();
    const double elapsed_s = static_cast<double>(now - debug.flown_ns) / ns_per_second;
    debug.flown_ns = now;
    return std::min(elapsed_s, longest_step_s);
}

FlightInput flight_input() {
    const RawSticks sticks = host_read_sticks();
    const auto stick = verdite::shape_stick({sticks.left_x, sticks.left_y}, flight_stick);
    const KfDebugSteps steps = kf_game_debug_steps();
    // A pad's shoulders rise and sink here; the strafe they are to the game is
    // the keyboard's alone.
    const bool sink = host_pad_button_down(SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    const bool rise = host_pad_button_down(SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    const int strafe = (rise ? 0 : steps.right) - (sink ? 0 : steps.left);
    const int climb = (rise || host_key_down(SDLK_SPACE) ? 1 : 0) - (sink || host_key_down(SDLK_LCTRL) ? 1 : 0);
    return {std::clamp(static_cast<float>(steps.forward) - stick.y, -1.0f, 1.0f),
            std::clamp(static_cast<float>(strafe) + stick.x, -1.0f, 1.0f), static_cast<float>(climb),
            host_key_down(SDLK_LSHIFT) || host_pad_button_down(SDL_GAMEPAD_BUTTON_LEFT_STICK)};
}

// Whether something other than the flight moved the player since its last step:
// a load, a warp, a scripted move. The game's own walk is much shorter.
bool moved_elsewhere() {
    constexpr int walk_reach = 4096;
    const KfDebugPlace place = kf_game_debug_place();
    return kf_game_player().region != debug.region || std::abs(place.x - debug.flown_to.x) > walk_reach ||
           std::abs(place.z - debug.flown_to.z) > walk_reach;
}

// The view trails the input; the bob and recoil the game adds stay on top.
KfDebugView trail_view(KfDebugView view, double elapsed_s) {
    const ViewAngles shown = debug.trailing_view.step({view.base_pitch, view.base_yaw}, debug.options.flight.trail_s, elapsed_s);
    const KfDebugView trailed{shown.pitch, shown.yaw, view.seen_pitch - view.base_pitch + shown.pitch,
                              view.seen_yaw - view.base_yaw + shown.yaw};
    kf_game_debug_set_view(trailed);
    return trailed;
}

void fly() {
    const double elapsed_s = seconds_since_last_flight();
    const bool cinematic = debug_switch_on(DebugSwitch::cinematic);
    KfDebugView view = kf_game_debug_view();
    if (cinematic)
        view = trail_view(view, elapsed_s);
    const FlightPoint at = debug.flight.step(flight_input(), {view.seen_pitch, view.seen_yaw}, debug.options.flight,
                                             cinematic ? debug.options.flight.glide_s : 0.0, elapsed_s);
    kf_game_debug_fly_to(static_cast<int>(at.x), static_cast<int>(at.y), static_cast<int>(at.z));
    debug.flown_to = kf_game_debug_place();
}

void update_flight() {
    const bool wanted = debug_switch_on(DebugSwitch::noclip);
    if (wanted && !debug.flying) {
        debug.entry = kf_game_debug_place();
        debug.flown_ns = host_clock_ns();
        resume_flight_here();
        report("noclip on at " + at_text(debug.entry));
    } else if (!wanted && debug.flying) {
        report("noclip off at " + at_text(kf_game_debug_place()) + "; F7 snaps to the floor");
    }
    debug.flying = wanted;
    if (!wanted)
        return;
    if (moved_elsewhere())
        resume_flight_here();
    fly();
}

// ---- The character ----

void hold_ratings() {
    for (const DebugStat &row : debug_stats())
        if (row.stat >= first_rating)
            kf_game_debug_set_stat(row.stat, debug.held_ratings[static_cast<std::size_t>(row.stat)]);
}

void note_ratings() {
    for (const DebugStat &row : debug_stats())
        if (row.stat >= first_rating)
            debug.held_ratings[static_cast<std::size_t>(row.stat)] = kf_game_debug_stat(row.stat);
}

void fill_vital(KfStat vital, KfStat most) {
    if (kf_game_debug_stat(vital) < kf_game_debug_stat(most))
        kf_game_debug_set_stat(vital, kf_game_debug_stat(most));
}

void give(int item, int times) {
    int given = 0;
    while (given < times && kf_game_debug_give_item(item))
        ++given;
    report("gave " + std::to_string(given) + " of item " + std::to_string(item) +
           (given < times ? "; no more can be carried" : ""));
}

void give_all() {
    int given = 0;
    const auto &names = debug_item_names();
    for (std::size_t id = 0; id < names.size(); ++id) {
        const int item = static_cast<int>(id);
        if (!names[id].empty() && kf_game_debug_item_count(item) == 0)
            given += kf_game_debug_give_item(item);
    }
    report("gave " + std::to_string(given) + " items");
}

bool in_play() { return debug.options.enabled && kf_game_player().in_area; }
bool invincible() { return in_play() && debug_switch_on(DebugSwitch::invincible); }

void player_updated() {
    // A request may make another (a panel's button in a report), for next time.
    const auto requests = std::exchange(debug.requests, {});
    for (const auto &run : requests)
        run();
    if (debug_switch_on(DebugSwitch::lock_ratings))
        hold_ratings();
    // A death under way when a switch went on is the game's to finish.
    if (kf_game_debug_player_dead())
        return;
    if (debug_switch_on(DebugSwitch::invincible))
        fill_vital(KF_STAT_HP, KF_STAT_MAX_HP);
    if (debug_switch_on(DebugSwitch::infinite_mp))
        fill_vital(KF_STAT_MP, KF_STAT_MAX_MP);
    if (debug_switch_on(DebugSwitch::invincible) || debug_switch_on(DebugSwitch::noclip))
        kf_game_debug_forget_fatal_fall();
    update_flight();
    debug.film_mode_turned = false;
}

// ---- The keys ----

void toggle(DebugSwitch which) { debug_set_switch(which, !debug_switch_on(which)); }

struct Hotkey {
    SDL_Keycode key;
    bool needs_shift; // F2 and F4 alone are the save states' keys, F8 the flash recorder's
    void (*run)();
};
constexpr std::array<Hotkey, 7> hotkeys = {{
    {SDLK_F3, false, [] { toggle(DebugSwitch::noclip); }},
    {SDLK_F4, true, [] { toggle(DebugSwitch::invincible); }},
    {SDLK_F5, false, [] { debug_save_bookmark(0); }},
    {SDLK_F6, false, [] { debug_restore_bookmark(0); }},
    {SDLK_F7, false, debug_snap_to_floor},
    {SDLK_F8, true, debug_return_to_entry},
    {SDLK_V, false, debug_toggle_film_mode},
}};
// In flight these are the flight's, not the game's.
constexpr std::array<SDL_Keycode, 3> flight_keys = {SDLK_SPACE, SDLK_LCTRL, SDLK_LSHIFT};

constexpr std::array<const char *, static_cast<std::size_t>(DebugSwitch::count)> switch_names = {
    "invincible", "infinite_mp", "peaceful", "speed", "noclip", "cinematic", "lock_ratings"};
constexpr std::array<const char *, static_cast<std::size_t>(DebugSwitch::count)> switch_labels = {
    "Invincibility", "Infinite MP",      "Enemies ignore you", "Speed multiplier",
    "Noclip flight", "Cinematic camera", "Hold these values"};

constexpr std::array<DebugStat, KF_STAT_COUNT> stat_rows = {{
    {KF_STAT_EXPERIENCE, "experience", "Progress", "Experience"},
    {KF_STAT_NEXT_LEVEL_EXPERIENCE, "next_level", "Progress", "Next level at"},
    {KF_STAT_LEVEL, "level", "Progress", "Level"},
    {KF_STAT_HP, "hp", "Vitals", "HP"},
    {KF_STAT_MAX_HP, "max_hp", "Vitals", "Max HP"},
    {KF_STAT_MP, "mp", "Vitals", "MP"},
    {KF_STAT_MAX_MP, "max_mp", "Vitals", "Max MP"},
    {KF_STAT_GOLD, "gold", "Vitals", "Gold"},
    {KF_STAT_BASE_STRENGTH, "base_strength", "Base attributes", "Base strength"},
    {KF_STAT_BASE_MAGIC, "base_magic", "Base attributes", "Base magic"},
    {KF_STAT_POISON, "poison", "Conditions", "Poison"},
    {KF_STAT_CURSE, "curse", "Conditions", "Curse"},
    {KF_STAT_DARK, "dark", "Conditions", "Dark"},
    {KF_STAT_SLOW, "slow", "Conditions", "Slow"},
    {KF_STAT_PARALYZE, "paralyze", "Conditions", "Paralyze"},
    {KF_STAT_STR_POWER, "str_power", "Power", "STR POWER"},
    {KF_STAT_MAG_POWER, "mag_power", "Power", "MAG POWER"},
    {KF_STAT_OFFENSE_SLASH, "offense.slash", "Offense", "Slash"},
    {KF_STAT_OFFENSE_CHOP, "offense.chop", "Offense", "Chop"},
    {KF_STAT_OFFENSE_STAB, "offense.stab", "Offense", "Stab"},
    {KF_STAT_OFFENSE_HOLY, "offense.holy", "Offense", "Holy"},
    {KF_STAT_OFFENSE_FIRE, "offense.fire", "Offense", "Fire"},
    {KF_STAT_OFFENSE_EARTH, "offense.earth", "Offense", "Earth"},
    {KF_STAT_OFFENSE_WIND, "offense.wind", "Offense", "Wind"},
    {KF_STAT_OFFENSE_WATER, "offense.water", "Offense", "Water"},
    {KF_STAT_DEFENSE_SLASH, "defense.slash", "Defense", "Slash"},
    {KF_STAT_DEFENSE_CHOP, "defense.chop", "Defense", "Chop"},
    {KF_STAT_DEFENSE_STAB, "defense.stab", "Defense", "Stab"},
    {KF_STAT_DEFENSE_POISON, "defense.poison", "Defense", "Poison"},
    {KF_STAT_DEFENSE_DARK, "defense.dark", "Defense", "Dark"},
    {KF_STAT_DEFENSE_FIRE, "defense.fire", "Defense", "Fire"},
    {KF_STAT_DEFENSE_EARTH, "defense.earth", "Defense", "Earth"},
    {KF_STAT_DEFENSE_WIND, "defense.wind", "Defense", "Wind"},
    {KF_STAT_DEFENSE_WATER, "defense.water", "Defense", "Water"},
}};
} // namespace

void debug_tools_start(const DebugOptions &options, const std::string &folder) {
    if (!folder.empty())
        debug.bookmarks_path = folder + "debug-bookmarks.json";
    debug_tools_set_options(options);
}

void debug_tools_set_options(const DebugOptions &options) {
    debug.options = options;
    if (!options.enabled) {
        debug.switches.fill(false);
        debug.requests.clear();
        debug.flying = false;
        return;
    }
    if (debug.bookmarks_read || debug.bookmarks_path.empty())
        return;
    debug.bookmarks_read = true;
    std::ostringstream text;
    if (std::ifstream file(debug.bookmarks_path, std::ios::binary); file)
        text << file.rdbuf();
    debug.bookmarks = bookmarks_parse(text.str());
}

bool debug_tools_enabled() { return debug.options.enabled; }

const char *debug_switch_label(DebugSwitch which) { return switch_labels.at(static_cast<std::size_t>(which)); }
const char *debug_switch_name(DebugSwitch which) { return switch_names[static_cast<std::size_t>(which)]; }

bool debug_switch_on(DebugSwitch which) {
    return debug.options.enabled && debug.switches[static_cast<std::size_t>(which)];
}

void debug_set_switch(DebugSwitch which, bool on) {
    if (!debug.options.enabled || debug_switch_on(which) == on)
        return;
    debug.switches[static_cast<std::size_t>(which)] = on;
    if (which == DebugSwitch::cinematic)
        debug.trailing_view.reset();
    if (which == DebugSwitch::lock_ratings && on)
        note_ratings();
    // Flight reports its own start and end, with the place.
    if (which != DebugSwitch::noclip)
        report(std::string(debug_switch_label(which)) + (on ? " on" : " off"));
}

void debug_toggle_film_mode() {
    constexpr std::array parts = {DebugSwitch::cinematic, DebugSwitch::peaceful, DebugSwitch::noclip};
    const bool on = std::all_of(parts.begin(), parts.end(), debug_switch_on);
    debug.film_mode_turned = true;
    for (const DebugSwitch part : parts)
        debug_set_switch(part, !on);
}

const Bookmarks &debug_bookmarks() { return debug.bookmarks; }

void debug_save_bookmark(int slot) {
    if (!slot_exists(slot))
        return;
    request([slot] {
        const KfDebugPlace place = kf_game_debug_place();
        bookmark_at(slot) = Bookmark{place.x, place.y, place.z, place.pitch, place.yaw, place.roll};
        write_bookmarks();
        report("bookmark " + std::to_string(slot + 1) + " saved at " + at_text(place));
    });
}

void debug_restore_bookmark(int slot) {
    if (!slot_exists(slot))
        return;
    request([slot] {
        const auto &bookmark = bookmark_at(slot);
        if (!bookmark) {
            report("bookmark " + std::to_string(slot + 1) + " is empty");
            return;
        }
        put_player({bookmark->x, bookmark->y, bookmark->z, bookmark->pitch, bookmark->yaw, bookmark->roll});
        report("bookmark " + std::to_string(slot + 1) + " restored at " + at_text(kf_game_debug_place()));
    });
}

void debug_clear_bookmark(int slot) {
    if (!slot_exists(slot))
        return;
    request([slot] {
        bookmark_at(slot).reset();
        write_bookmarks();
        report("bookmark " + std::to_string(slot + 1) + " cleared");
    });
}

void debug_move_to(s32 x, s32 y, s32 z) {
    request([=] {
        KfDebugPlace place = kf_game_debug_place();
        const FlightPoint at = flight_bounded({static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)});
        place.x = static_cast<int>(at.x);
        place.y = static_cast<int>(at.y);
        place.z = static_cast<int>(at.z);
        put_player(place);
        report("moved to " + at_text(kf_game_debug_place()));
    });
}

void debug_snap_to_floor() {
    request([] {
        kf_game_debug_snap_to_floor();
        resume_flight_here();
        report("snapped to the floor at " + at_text(kf_game_debug_place()));
    });
}

void debug_return_to_entry() {
    request([] {
        if (debug.flown_ns == 0) {
            report("no flight to go back from");
            return;
        }
        KfDebugPlace place = kf_game_debug_place(); // the view stays
        place.x = debug.entry.x;
        place.y = debug.entry.y;
        place.z = debug.entry.z;
        put_player(place);
        report("returned to " + at_text(kf_game_debug_place()));
    });
}

std::string debug_entry_text() {
    if (debug.flown_ns == 0)
        return "";
    const KfDebugPlace now = kf_game_debug_place();
    const double away = std::hypot(now.x - debug.entry.x, now.y - debug.entry.y, now.z - debug.entry.z);
    return at_text(debug.entry) + ", " + std::to_string(std::lround(away)) + " units away";
}

void debug_warp(int region) {
    if (!in_play())
        return;
    if (!area_warp_request(region, [](int asked, const char *why) {
            report(why ? "no warp: " + std::string(why) : "warped to area " + std::to_string(asked));
        }))
        report("no area " + std::to_string(region));
}

void debug_full_heal() {
    request([] {
        fill_vital(KF_STAT_HP, KF_STAT_MAX_HP);
        fill_vital(KF_STAT_MP, KF_STAT_MAX_MP);
        report("healed");
    });
}

void debug_cure_conditions() {
    request([] {
        for (const KfStat condition : {KF_STAT_POISON, KF_STAT_CURSE, KF_STAT_DARK, KF_STAT_SLOW, KF_STAT_PARALYZE})
            kf_game_debug_set_stat(condition, 0);
        kf_game_debug_recalculate(); // the curse's cost comes off STR POWER
        report("cured");
    });
}

void debug_level_up(int times) {
    request([times] {
        const int gained = kf_game_debug_level_up(times);
        report("gained " + std::to_string(gained) + " levels, now " + std::to_string(kf_game_debug_stat(KF_STAT_LEVEL)));
    });
}

void debug_recalculate() {
    request([] {
        kf_game_debug_recalculate();
        report("ratings recalculated");
    });
}

void debug_give_item(int item, int times) {
    request([item, count = std::clamp(times, 0, most_held)] { give(item, count); });
}

void debug_give_all_items() { request(give_all); }

void debug_clear_items() {
    request([] {
        for (int item = 0; item < KF_ITEM_COUNT; ++item)
            kf_game_set_item_count(item, 0);
        report("items cleared");
    });
}

std::span<const DebugStat> debug_stats() { return stat_rows; }

void debug_set_stat(KfStat stat, int amount) {
    request([stat, amount] {
        kf_game_debug_set_stat(stat, amount);
        debug.held_ratings[static_cast<std::size_t>(stat)] = kf_game_debug_stat(stat);
        const auto row = std::find_if(stat_rows.begin(), stat_rows.end(),
                                      [stat](const DebugStat &entry) { return entry.stat == stat; });
        report(std::string(row->name) + " set to " + std::to_string(kf_game_debug_stat(stat)));
    });
}

const std::vector<std::string> &debug_item_names() {
    static const std::vector<std::string> names = [] {
        std::vector<std::string> read;
        read.reserve(KF_ITEM_COUNT);
        for (int item = 0; item < KF_ITEM_COUNT; ++item)
            read.push_back(item_name({kf_game_debug_item_glyphs(item), KF_ITEM_GLYPHS}));
        return read;
    }();
    return names;
}

std::vector<ItemCategory> debug_item_categories() { return item_categories(debug_item_names()); }

void debug_set_item_count(int item, int count) {
    request([item, count] {
        const char *why = kf_game_set_item_count(item, count);
        report(why ? std::string(why) : "item " + std::to_string(item) + " set to " + std::to_string(count));
    });
}

const std::string &debug_status() { return debug.status; }

bool debug_tools_key_down(DebugKeyPress press) {
    if (!debug.options.enabled || !debug.options.hotkeys)
        return false;
    for (const Hotkey &hotkey : hotkeys)
        if (hotkey.key == press.key && (press.shift || !hotkey.needs_shift)) {
            hotkey.run();
            return true;
        }
    return debug.flying && std::find(flight_keys.begin(), flight_keys.end(), press.key) != flight_keys.end();
}

void debug_tools_pad_button_down(int button) {
    if (debug.options.enabled && debug.options.hotkeys && button == SDL_GAMEPAD_BUTTON_MISC1)
        debug_toggle_film_mode();
}
} // namespace kf

// Game thread: every HP change that is not a hit, and a hit's loss.
extern "C" int kf_hook_player_hp_change(int delta) { return delta < 0 && kf::invincible() ? 0 : delta; }

// Game thread: player_death_begin, the one way into the death.
extern "C" int kf_hook_player_may_die(void) {
    return !kf::invincible() && !(kf::in_play() && kf::debug_switch_on(kf::DebugSwitch::noclip));
}

// Game thread: actor_select_best_target, a creature choosing what to do.
extern "C" int kf_hook_enemy_player_distance(int distance) {
    return kf::debug_switch_on(kf::DebugSwitch::peaceful) ? kf::across_the_map : distance;
}

// Game thread: player_update_camera_rotation, before the update's turn and walk.
extern "C" int kf_hook_player_step_limit(int limit) {
    using namespace kf;
    if (limit <= 0 || !debug_switch_on(DebugSwitch::speed) || debug_switch_on(DebugSwitch::noclip))
        return limit;
    constexpr float most = 0x7FFF; // the velocities are 16-bit
    return static_cast<int>(
        std::lround(std::clamp(static_cast<float>(limit) * debug.options.speed_multiplier, 1.0f, most)));
}

// Game thread: the end of player_recalculate_combat_stats.
extern "C" void kf_hook_combat_stats_reworked(void) {
    if (kf::debug_switch_on(kf::DebugSwitch::lock_ratings))
        kf::hold_ratings();
}

// Game thread: player_update_frame, once the player has moved and the view is
// composed, before the map notes where they stand.
extern "C" void kf_hook_player_updated(void) {
    if (kf::in_play())
        kf::player_updated();
}
