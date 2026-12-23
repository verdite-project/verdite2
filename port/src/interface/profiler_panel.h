#ifndef KF_INTERFACE_PROFILER_PANEL_H
#define KF_INTERFACE_PROFILER_PANEL_H

// The profiler's panel, on Shift+P, over kf/platform/profiler.h: for the mouse,
// with the game playing on behind it, as the debug panel is.

#include "window.h"

namespace kf {
std::unique_ptr<InterfaceWindow> make_profiler_panel();
}

#endif // KF_INTERFACE_PROFILER_PANEL_H
