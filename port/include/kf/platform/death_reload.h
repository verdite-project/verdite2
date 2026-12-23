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
    int slot = 0; // gameplay.reload_slot: a memory card slot, 1 to 3; 0 is the one last used
};

// What a death goes back to.
struct ReloadFrom {
    enum class Kind : std::uint8_t { nothing, card_slot, save_state } kind = Kind::nothing;
    int slot = 0; // card_slot's
    bool operator==(const ReloadFrom &) const = default;
};
// card_slot: the one last used, 0 for none. A chosen slot goes before a save state.
constexpr ReloadFrom reload_from(const DeathReloadOptions &options, bool has_save_state, int card_slot) {
    using Kind = ReloadFrom::Kind;
    if (options.slot != 0)
        return {Kind::card_slot, options.slot};
    if (has_save_state)
        return {Kind::save_state, 0};
    return card_slot != 0 ? ReloadFrom{Kind::card_slot, card_slot} : ReloadFrom{};
}
void death_reload_set_options(const DeathReloadOptions &options);

// The death's length before the reload, in host-clock time (turbo moves it too).
inline constexpr std::uint64_t death_hold_ms = 2000;

// Between updates (kf_hook_game_between_updates): runs a due reload.
void death_reload_between_updates();
// The game is another one now: a save state was loaded.
void death_reload_forget();
}

#endif // KF_PLATFORM_DEATH_RELOAD_H
