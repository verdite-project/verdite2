#ifndef KF_INTERFACE_SETTINGS_WINDOW_H
#define KF_INTERFACE_SETTINGS_WINDOW_H

// The settings window, "settings", on F1: main's (settings_options.h says what
// is on it), moved about by mouse, keys or pad. The game stands still behind it
// and shows each change as it is made; every change is saved at once.

#include "window.h"

#include <memory>

namespace kf {
std::unique_ptr<InterfaceWindow> make_settings_window();
}

#endif // KF_INTERFACE_SETTINGS_WINDOW_H
