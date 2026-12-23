#include <kf/platform/death_reload.h>
#include <kf/platform/game_bridge.h>
#include <kf/platform/game_hooks.h>
#include <kf/platform/host.h>
#include <kf/platform/save_states.h>

#include <verdite/agent.h>

#include <cstdio>
#include <string>

namespace kf {
namespace {
constexpr std::uint64_t ns_per_ms = 1'000'000;

struct DeathReload {
    DeathReloadOptions options;
    bool holding;          // the death is held for a reload
    std::uint64_t died_ns; // host clock at the hold's start
    bool gave_up;          // this death goes on as the game would have it
};
DeathReload death;

ReloadFrom reload_now() { return reload_from(death.options, save_states_newest(), kf_game_death_reload_slot()); }

void report(const std::string &line) {
    std::printf("kf2: %s\n", line.c_str());
    verdite::agent_note("{\"deathReload\":" + verdite::json_quote(line) + "}");
}
} // namespace

void death_reload_set_options(const DeathReloadOptions &options) { death.options = options; }

void death_reload_between_updates() {
    if (!death.holding || host_clock_ns() - death.died_ns < death_hold_ms * ns_per_ms)
        return;
    const ReloadFrom from = reload_now();
    if (from.kind == ReloadFrom::Kind::save_state) {
        save_states_reload_newest(); // before the next update; one that cannot load is no longer the newest
        return;
    }
    death.holding = false;
    const char *why =
        from.kind == ReloadFrom::Kind::card_slot ? kf_game_reload_save(from.slot) : "no save to reload";
    if (why) {
        death.gave_up = true;
        report(std::string("reload on death: ") + why);
        return;
    }
    report("reloaded slot " + std::to_string(from.slot) + " after a death");
}
void death_reload_forget() {
    death.holding = false;
    death.gave_up = false;
}
} // namespace kf

// Game thread: GAME's death sequence, each update while it is held.
extern "C" int kf_hook_player_death_hold(void) {
    using namespace kf;
    if (death.gave_up) {
        // The update after a refusal is past frame 31; the next death starts afresh.
        death.gave_up = false;
        return 0;
    }
    if (death.holding)
        return 1;
    if (!death.options.enabled || !kf_game_death_is_final() || reload_now().kind == ReloadFrom::Kind::nothing)
        return 0;
    death.holding = true;
    death.died_ns = host_clock_ns();
    return 1;
}
