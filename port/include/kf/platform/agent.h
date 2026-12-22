#ifndef KF_PLATFORM_AGENT_H
#define KF_PLATFORM_AGENT_H

// The agent channel for King's Field: a state beacon on stdout (KF_AGENT=1) and
// a command channel on 127.0.0.1 (KF_SHELL=1, or a port number), on
// libverdite's agent. A program can watch and drive the game without a person.

#include <kf/platform/analog.h>
#include <kf/platform/types.h>

#include <optional>

namespace kf {
// Reads KF_SHELL and KF_AGENT; starts nothing when both are off.
void agent_start();
// Each host poll: runs queued commands and emits the beacon.
void agent_poll();
// A program (OPEN.EXE, GAME.EXE...) starts: no area until GAME updates again. Game thread.
void agent_note_program();
// The pad buttons an agent's press holds now (PlayStation pad bits).
u32 agent_buttons();
// The stick deflection an agent's stick command holds now; empty when none.
std::optional<RawSticks> agent_sticks();
}

#endif // KF_PLATFORM_AGENT_H
