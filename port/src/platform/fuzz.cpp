#include <kf/platform/console_clock.h>
#include <kf/platform/fuzz.h>
#include <kf/platform/game_bridge.h>
#include <kf/platform/game_trace.h>
#include <kf/platform/host.h>
#include <kf/psx/sdk.h>

#include <verdite/agent.h>
#include <verdite/fuzz.h>
#include <verdite/state_trace.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace kf {
namespace {
// GAME's default pad masks (main.c's pad_*_mask), PlayStation pad bits.
constexpr u32 pad_forward = 0x1000, pad_back = 0x4000, pad_turn_left = 0x8000, pad_turn_right = 0x2000;
constexpr u32 pad_strafe_left = 0x0004, pad_strafe_right = 0x0008, pad_look_up = 0x0002, pad_look_down = 0x0001;
constexpr u32 pad_action = 0x0040, pad_menu = 0x0020, pad_square = 0x0080, pad_magic = 0x0010;
constexpr u32 pad_start = 0x0800, pad_select = 0x0100;

constexpr long default_ticks = 72000;
constexpr int warp_per_10000 = 4;
constexpr int settle_after_warp = 120;
// GAME's tile map, in world units (80 tiles of 0x800: MAP_WORLD_GRID_SIDE, MAP_CELL_POSITION_SHIFT).
constexpr int world_side = 80 << 11;

struct FuzzState {
    bool turbo;
    bool active;
    std::uint64_t updates;
    std::vector<std::string> skipped;
    std::optional<verdite::StateTrace> trace;
};
FuzzState fuzz;

const char *env(const char *name) {
    const char *value = std::getenv(name);
    return value && *value ? value : nullptr;
}

long env_number(const char *name, long fallback) {
    const char *text = env(name);
    if (!text)
        return fallback;
    char *end = nullptr;
    const long value = std::strtol(text, &end, 10);
    return *end ? fallback : value;
}

std::vector<std::string> split_list(const char *text) {
    std::vector<std::string> items;
    if (!text)
        return items;
    std::string item;
    for (const char *at = text;; ++at) {
        if (*at == ',' || *at == '\0') {
            if (!item.empty())
                items.push_back(item);
            item.clear();
            if (*at == '\0')
                return items;
        } else {
            item += *at;
        }
    }
}

// In game-clock ticks (60 a second), after Verdite1's weights.
std::vector<verdite::FuzzPress> play_presses() {
    return {
        {"walk", pad_forward, 180, 20, 240},
        {"walk-left", pad_forward | pad_turn_left, 60, 20, 240},
        {"walk-right", pad_forward | pad_turn_right, 60, 20, 240},
        {"back-up", pad_back, 60, 12, 80},
        {"turn-left", pad_turn_left, 70, 8, 80},
        {"turn-right", pad_turn_right, 70, 8, 80},
        {"strafe-left", pad_strafe_left, 40, 12, 100},
        {"strafe-right", pad_strafe_right, 40, 12, 100},
        {"look-up", pad_look_up, 20, 4, 24},
        {"look-down", pad_look_down, 20, 4, 24},
        {"action", pad_action, 160, 4, 12},
        {"magic", pad_magic, 40, 4, 12},
        {"square", pad_square, 30, 4, 12},
        {"menu", pad_menu, 20, 6, 6},
        {"start", pad_start, 5, 6, 6},
        {"select", pad_select, 3, 6, 6},
        {"idle", 0, 92, 4, 60},
    };
}

// The title, NEW/LOAD, and the in-game menus.
std::vector<verdite::FuzzPress> menu_presses() {
    return {
        {"menu-down", pad_back, 35, 6, 6},
        {"menu-up", pad_forward, 25, 6, 6},
        {"menu-right", pad_turn_right, 12, 6, 6},
        {"menu-left", pad_turn_left, 12, 6, 6},
        {"menu-confirm", pad_action, 60, 6, 6},
        {"menu-back", pad_menu, 30, 6, 6},
        {"menu-start", pad_start, 10, 6, 6},
    };
}

std::optional<std::string> choose_warp(verdite::FuzzRandom &random) {
    if (!kf_game_player().in_area)
        return std::nullopt;
    return std::to_string(random.below(KF_GAME_REGION_COUNT));
}

bool run_warp(std::string_view args) {
    const std::string text(args);
    char *end = nullptr;
    const long region = std::strtol(text.c_str(), &end, 10);
    if (*end || region < 0 || region >= KF_GAME_REGION_COUNT)
        return false;
    const char *why = kf_game_warp(static_cast<int>(region));
    if (why)
        verdite::fuzz_note(std::string("warp-refused: ") + why);
    return why == nullptr;
}

std::vector<verdite::FuzzMacro> macros() {
    return {{"warp", warp_per_10000, choose_warp, run_warp, settle_after_warp}};
}

std::optional<std::string> check_vitals() {
    const KfGamePlayer player = kf_game_player();
    if (!player.in_area)
        return std::nullopt;
    if (player.hp > player.max_hp || player.mp > player.max_mp || player.hp < 0 || player.mp < 0) {
        char text[96];
        std::snprintf(text, sizeof text, "hp %d/%d mp %d/%d", player.hp, player.max_hp, player.mp, player.max_mp);
        return text;
    }
    return std::nullopt;
}

std::optional<std::string> check_region() {
    const KfGamePlayer player = kf_game_player();
    if (!player.in_area || (player.region >= 0 && player.region < KF_GAME_REGION_COUNT))
        return std::nullopt;
    return "region " + std::to_string(player.region);
}

std::optional<std::string> check_position() {
    const KfGamePlayer player = kf_game_player();
    if (!player.in_area || (player.x >= 0 && player.z >= 0 && player.x < world_side && player.z < world_side))
        return std::nullopt;
    return "x " + std::to_string(player.x) + " z " + std::to_string(player.z);
}

std::vector<verdite::FuzzInvariant> invariants() {
    std::vector<verdite::FuzzInvariant> all = {
        {"vitals", check_vitals},
        {"region", check_region},
        {"position", check_position},
    };
    std::erase_if(all, [](const verdite::FuzzInvariant &invariant) {
        return std::find(fuzz.skipped.begin(), fuzz.skipped.end(), invariant.name) != fuzz.skipped.end();
    });
    return all;
}

std::string status_fields() {
    const KfGamePlayer player = kf_game_player();
    char text[160];
    std::snprintf(text, sizeof text, ",\"inArea\":%s,\"region\":%d,\"hp\":%d", player.in_area ? "true" : "false",
                  player.region, player.hp);
    return text;
}

[[noreturn]] void finish(int exit_code) {
    std::fflush(stdout);
    host_shutdown();
    std::exit(exit_code);
}

// One of GAME's trace functions as a region of the trace.
verdite::TraceRegion game_region(const char *name, void (*write)(const KfTraceSink *)) {
    return {name, [write](std::vector<std::byte> &out) {
                const KfTraceSink sink = {&out, [](void *into, const void *bytes, unsigned size) {
                                              const auto *first = static_cast<const std::byte *>(bytes);
                                              auto &all = *static_cast<std::vector<std::byte> *>(into);
                                              all.insert(all.end(), first, first + size);
                                          }};
                write(&sink);
            }};
}

// Pointer-free state only, so two runs of one build compare.
std::vector<verdite::TraceRegion> trace_regions() {
    return {
        {"player", [](std::vector<std::byte> &out) {
             const KfGamePlayer player = kf_game_player();
             const auto *bytes = reinterpret_cast<const std::byte *>(&player);
             out.insert(out.end(), bytes, bytes + sizeof player);
         }},
        {"rand", [](std::vector<std::byte> &out) {
             const unsigned int state = kf_psx_random_state();
             const auto *bytes = reinterpret_cast<const std::byte *>(&state);
             out.insert(out.end(), bytes, bytes + sizeof state);
         }},
        game_region("character", kf_game_trace_character),
        game_region("creatures", kf_game_trace_creatures),
        game_region("objects", kf_game_trace_objects),
        game_region("effects", kf_game_trace_effects),
        game_region("events", kf_game_trace_events),
        game_region("map", kf_game_trace_map),
    };
}

verdite::FuzzConfig fuzz_config(std::uint64_t seed) {
    verdite::FuzzConfig config;
    config.tag = "KF2";
    config.seed = seed;
    config.ticks = static_cast<std::uint64_t>(std::max(env_number("KF_FUZZ_TICKS", default_ticks), 1L));
    if (const char *replay = env("KF_FUZZ_REPLAY"))
        config.replay = replay;
    config.recording = env("KF_FUZZ_OUT") ? env("KF_FUZZ_OUT") : "fuzz-input.log";
    config.stop_on_violation = verdite::agent_switch_from(env("KF_FUZZ_STOP"));
    const char *macros_switch = env("KF_FUZZ_MACROS");
    config.macros = !macros_switch || std::strcmp(macros_switch, "0") != 0;
    config.macro_rate_percent = static_cast<int>(env_number("KF_FUZZ_MACRORATE", 100));
    config.status_every_ticks = static_cast<int>(env_number("KF_FUZZ_STATUS", 3600));
    config.presses = play_presses();
    config.menu_presses = menu_presses();
    config.escape = {pad_menu, pad_menu, pad_menu, pad_action};
    config.macros_table = macros();
    config.invariants = invariants();
    // Until an area is up the pad is on the title, NEW/LOAD and loading screens.
    config.in_menu = [] { return !kf_game_player().in_area; };
    config.status = status_fields;
    config.finish = finish;
    return config;
}
} // namespace

void fuzz_configure() {
    fuzz.turbo = env("KF_FUZZ") || env("KF_FUZZ_REPLAY");
    if (fuzz.turbo)
        host_set_turbo(true);
}

void fuzz_start() {
    if (const char *path = env("KF_TRACE")) {
        fuzz.trace = verdite::StateTrace::create(path, trace_regions());
        if (!fuzz.trace)
            std::fprintf(stderr, "[KF2] trace: cannot write %s\n", path);
    }
    if (!fuzz.turbo)
        return;
    const char *seed_text = env("KF_FUZZ");
    const auto seed = seed_text ? std::strtoull(seed_text, nullptr, 10) : 0;
    fuzz.skipped = split_list(env("KF_FUZZ_SKIP"));
    fuzz.active = verdite::fuzz_start(fuzz_config(seed));
    if (!fuzz.active)
        return;
    const auto game_seed = env_number("KF_FUZZ_GAME_SEED", static_cast<long>(verdite::fuzz_seed() & 0x7fffffffu));
    kf_psx_srand(static_cast<unsigned int>(game_seed));
}

void fuzz_poll() {
    if (fuzz.active)
        verdite::fuzz_poll(console_clock_tick());
}

u32 fuzz_buttons() { return fuzz.active ? verdite::fuzz_buttons(console_clock_tick()) : 0; }

void fuzz_between_updates() {
    ++fuzz.updates;
    if (fuzz.trace)
        fuzz.trace->record(fuzz.updates, console_clock_tick());
    if (fuzz.active)
        verdite::fuzz_between_updates(console_clock_tick());
}

void fuzz_resume(std::uint64_t updates) {
    fuzz.updates = updates;
    if (fuzz.active)
        verdite::fuzz_resume(updates, console_clock_tick());
}
} // namespace kf
