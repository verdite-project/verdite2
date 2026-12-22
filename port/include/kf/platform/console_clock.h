#ifndef KF_PLATFORM_CONSOLE_CLOCK_H
#define KF_PLATFORM_CONSOLE_CLOCK_H

// The time the running game lives by: its vertical blanks, its drive and its
// sound. It runs with the host clock (kf/platform/host.h), stops when that
// stops, and is part of a save state: a load puts it back, so everything the
// game measures goes on as it would have. What belongs to the player or the
// window (a key's hold, the mouse) uses the host clock, which never jumps.
//
// Game thread.

#include <cstdint>

namespace kf {
std::uint64_t console_clock_ns();
std::uint64_t console_clock_tick(); // 60 a second
void console_wait_until_ns(std::uint64_t target_ns);
void console_wait_until_tick(std::uint64_t tick);
// Runs on from now_ns: a save state's load.
void console_clock_set(std::uint64_t now_ns);
}

#endif // KF_PLATFORM_CONSOLE_CLOCK_H
