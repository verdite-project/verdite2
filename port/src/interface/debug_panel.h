#ifndef KF_INTERFACE_DEBUG_PANEL_H
#define KF_INTERFACE_DEBUG_PANEL_H

// The debug panel, main's KF2 Debug: a panel at the left over
// kf/platform/debug_tools.h, for the mouse, with Shift+F2. The game plays on
// behind it and keeps the keys and the pad; only a number or the search being
// typed takes the keys. There with debug.enabled.

#include "window.h"

namespace kf {
std::unique_ptr<InterfaceWindow> make_debug_panel();
}

#endif // KF_INTERFACE_DEBUG_PANEL_H
