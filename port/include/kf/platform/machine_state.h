#ifndef KF_PLATFORM_MACHINE_STATE_H
#define KF_PLATFORM_MACHINE_STATE_H

// The whole running game at one moment, as named blocks: GAME's own memory and
// its region modules', the heap, and everything the console's libraries keep
// for it (clock, events, drive, drawing state, video memory, sound). All of it
// or nothing: there is no list of important variables. How the pointers in it
// survive a new process is in port/src/runtime/state_memory.h.
//
// A state is true only where nothing of the game is on the stack: call these
// from kf_hook_game_between_updates, before anything else runs there.
//
// Game thread.

#include <verdite/state_file.h>

#include <functional>
#include <span>
#include <string>
#include <vector>

namespace kf {
struct MachineCapture {
    std::vector<verdite::StateBlock> blocks;
    std::string problem; // why there are none
};
MachineCapture machine_capture();

// Reads and checks every block and changes nothing. put_back then lays the
// state over the running game, and cannot fail.
struct MachineRead {
    std::function<void()> put_back;
    std::string problem; // why there is none
};
MachineRead machine_read(std::vector<verdite::StateBlock> blocks);

// What a state must agree with to load here: the fingerprint of GAME's
// variables, their places and sizes (cmake/state_layout.cmake), with the
// version of what the blocks hold.
std::string machine_layout();
}

#endif // KF_PLATFORM_MACHINE_STATE_H
