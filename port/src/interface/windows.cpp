// The interface's windows and the keys that open them (window.h).
#include "debug_panel.h"
#include "map_window.h"
#include "profiler_panel.h"
#include "settings_window.h"
#include "setup_window.h"
#include "update_window.h"
#include "window.h"

#include <array>

namespace kf {
namespace {
// By the key's place, as the game's letter keys are.
constexpr std::array<WindowKey, 5> keys = {{{SDL_SCANCODE_F1, false, "settings"},
                                              {SDL_SCANCODE_F2, true, "debug"},
                                              {SDL_SCANCODE_P, true, "profiler"},
                                              {SDL_SCANCODE_G, false, "map"},
                                              {SDL_SCANCODE_N, false, "minimap"}}};
using Maker = std::unique_ptr<InterfaceWindow> (*)();
constexpr std::array<Maker, 7> makers = {make_minimap_window, make_map_window,      make_debug_panel,  make_profiler_panel,
                                         make_settings_window, make_setup_window, make_update_window};
} // namespace

std::vector<std::unique_ptr<InterfaceWindow>> make_interface_windows() {
    std::vector<std::unique_ptr<InterfaceWindow>> windows;
    windows.reserve(makers.size());
    for (const Maker make : makers)
        windows.push_back(make());
    return windows;
}

std::span<const WindowKey> interface_window_keys() { return keys; }

void InterfaceWindow::open() {
    if (open_)
        return;
    open_ = true;
    opened();
}

void InterfaceWindow::close() {
    if (!open_)
        return;
    open_ = false;
    closed();
}
} // namespace kf
