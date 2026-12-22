#ifndef KF_PLATFORM_CRASH_HANDLER_H
#define KF_PLATFORM_CRASH_HANDLER_H

// The half of the crash report (kf/platform/crash_report.h) that each system
// does its own way: catching the crash, writing the file, naming the stack. One
// crash_handler_<system>.cpp is linked.

#include <string_view>

namespace kf {
// From now on a crash writes crash-<seconds>.txt to directory, which ends with a
// separator, and then ends the program as it would have ended.
void crash_handler_install(std::string_view directory);

// What crash_report.cpp hands the handler: the program and the player's state,
// ready to write. Safe to call while crashing.
const char *crash_state_ready();
} // namespace kf

#endif // KF_PLATFORM_CRASH_HANDLER_H
