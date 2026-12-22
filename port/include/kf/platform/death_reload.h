#ifndef KF_PLATFORM_DEATH_RELOAD_H
#define KF_PLATFORM_DEATH_RELOAD_H

// Reload on death: King's Field II has no retry. A death without the revival
// item starts a new game; with this on, the death plays for death_hold_ms and
// the last save this session is loaded instead: the memory card's through the
// game's own in-game load, or the save state made or loaded since
// (save_states.h). Verdite2's AutoReload, on the decomp.

#include <cstdint>

namespace kf {
struct DeathReloadOptions {
    bool enabled = true;
};
void death_reload_set_options(const DeathReloadOptions &options);

// The death's length before the reload, in host-clock time (turbo moves it too).
inline constexpr std::uint64_t death_hold_ms = 2000;

// Between updates (kf_hook_game_between_updates): runs a due reload.
void death_reload_between_updates();
// The game is another one now: a save state was loaded.
void death_reload_forget();
}

#endif // KF_PLATFORM_DEATH_RELOAD_H
