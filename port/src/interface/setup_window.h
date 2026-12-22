#ifndef KF_INTERFACE_SETUP_WINDOW_H
#define KF_INTERFACE_SETUP_WINDOW_H

// The setup's window, "setup": opens by itself before the first game
// (setup_spec.h's version not seen; KF_SETUP=1 always, KF_SETUP=0 never), and
// from RUN SETUP in the game's menu. The game stands still behind it. Nothing
// changes until Finish, which saves every choice at once.

#include "window.h"

#include <memory>

namespace kf {
std::unique_ptr<InterfaceWindow> make_setup_window();
}

#endif // KF_INTERFACE_SETUP_WINDOW_H
