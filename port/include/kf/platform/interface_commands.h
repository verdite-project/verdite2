#ifndef KF_PLATFORM_INTERFACE_COMMANDS_H
#define KF_PLATFORM_INTERFACE_COMMANDS_H

// The interface (kf/platform/interface.h) on the agent channel: "ui", which
// opens and closes its windows, says what they show, moves the mouse over them,
// types, and takes a picture of the whole window. Keys, clicks and pad buttons
// are the agent's own, through the window's events.

#include <verdite/agent.h>

#include <vector>

namespace kf {
std::vector<verdite::AgentCommand> interface_commands();
}

#endif // KF_PLATFORM_INTERFACE_COMMANDS_H
