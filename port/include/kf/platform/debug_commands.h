#ifndef KF_PLATFORM_DEBUG_COMMANDS_H
#define KF_PLATFORM_DEBUG_COMMANDS_H

// The debug tools on the agent channel (kf/platform/debug_tools.h): "debug",
// "debugset", "debugdo", "stats", "setstat" and "items". All but "debug" answer
// with an error while debug.enabled is off.

#include <verdite/agent.h>

#include <vector>

namespace kf {
std::vector<verdite::AgentCommand> debug_commands();
}

#endif // KF_PLATFORM_DEBUG_COMMANDS_H
