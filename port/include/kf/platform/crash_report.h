#ifndef KF_PLATFORM_CRASH_REPORT_H
#define KF_PLATFORM_CRASH_REPORT_H

// Crash reports: when the port dies of a fatal signal (a bad read, an abort),
// it writes crash-<seconds>.txt to the user folder before it goes: the signal,
// the version, the program running, the player's last state and a backtrace, and says where
// on stderr. The state is formatted ahead of time, between GAME's updates, so
// the handler only writes bytes (async-signal-safe). Verdite2's CrashDump, on
// the decomp. Off under the sanitizers, which report crashes themselves.

#include <kf/platform/game_bridge.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace kf {
// Installs the handlers; reports go in directory (ends with a separator).
void crash_report_install(const std::string &directory, std::string_view version);
// The program now running (PSX.EXE, GAME.EXE...). Game thread.
void crash_report_note_program(std::string_view program);
// Between two of GAME's updates: the player's state as of now. Game thread.
void crash_report_note_player(const KfGamePlayer &player);

// The text a report carries for the program and player (no trailing newline
// needed by callers), at most capacity - 1 bytes.
std::size_t crash_state_text(char *buffer, std::size_t capacity, std::string_view program, const KfGamePlayer &player);
}

#endif // KF_PLATFORM_CRASH_REPORT_H
