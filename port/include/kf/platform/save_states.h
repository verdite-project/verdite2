#ifndef KF_PLATFORM_SAVE_STATES_H
#define KF_PLATFORM_SAVE_STATES_H

// Save states: F2 saves the whole running game to the chosen slot, F4 loads
// it. Ten slots, and a history of the last few saves; the game's own memory
// card saves are separate and never touched. main's SaveStates, on the decomp:
// docs/verdite-port.md, "Save states".
//
// Asking is free at any time. The work is done between two of GAME's updates:
// a save that finds no such moment within a second is refused with a message (a
// menu, a sign or a conversation is open), and a load waits for it. From the
// title or the ending a load starts the game itself. A file is read and checked
// when the load is asked for, and nothing changes unless all of it is good.
//
//     KF_STATES=0            off: no keys, no files
//     KF_STATES_DIR=<folder> where the states are, for a test
//     KF_STATE_LOAD=<slot>   load the slot as soon as a program runs
//     KF_STATE_SAVE=<update>:<slot>[,...]  save at that update of GAME's
//
// Game thread.

#include <verdite/state_store.h>

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace kf {
struct SaveStateOptions {
    int slot = 0; // what F2 and F4 use, 0 to 9
};
void save_states_set_options(const SaveStateOptions &options);

// At start: the folder the states' own folder is in, with its separator.
void save_states_start(const std::string &user_folder);

// ---- asking: the keys, the settings, the agent
void save_states_request_save(int slot);
// Into a file of its own, not a slot, for the flash recorder: no message to the player, and
// neither the history nor a death's reload knows of it.
void save_states_request_file(const std::filesystem::path &path);
void save_states_request_load(verdite::StatePlace place);
void save_states_save_key(); // F2 and F4, with the chosen slot
void save_states_load_key();
// What a place holds, for a list ("area 2, level 1, HP 30/30, 5 min ago"); nothing when empty.
std::optional<std::string> save_states_describe(verdite::StatePlace place);
std::vector<verdite::StatePlace> save_states_history(); // newest first
const std::string &save_states_last_message();

// The player's own data the port keeps outside GAME's memory: rides in every
// state as a block of its own, under its name, so it may change on its own.
struct StateCompanion {
    const char *name;
    std::vector<std::byte> (*capture)();
    // Null when the block is not one this build can use; else what puts it
    // back. A state without the block, or with a bad one, loads without it.
    std::function<void()> (*read)(std::span<const std::byte> bytes);
};
void save_states_carry(const StateCompanion &companion);

// ---- reload on death
// Whether a state was made or loaded after the memory card was last used, so a
// death goes back to it.
bool save_states_newest();
void save_states_reload_newest();

// ---- the game's side
void save_states_between_updates(); // first of all in kf_hook_game_between_updates
void save_states_poll();            // every host poll: refusals, waiting, finished writes
void save_states_program_started(); // OPEN, GAME or END was loaded
void save_states_after_vblank();    // may start GAME for a load, and then not return
}

#endif // KF_PLATFORM_SAVE_STATES_H
