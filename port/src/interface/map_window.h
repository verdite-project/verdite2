#ifndef KF_INTERFACE_MAP_WINDOW_H
#define KF_INTERFACE_MAP_WINDOW_H

// The map (kf/platform/area_map.h), with map.enabled: the whole area over the
// picture, with G or a pad button, while the game stands still; and the tiles
// around the player in the top right corner, with N, which the game plays on
// behind, until it is quit.

#include "window.h"

namespace kf {
std::unique_ptr<InterfaceWindow> make_map_window();
std::unique_ptr<InterfaceWindow> make_minimap_window();
} // namespace kf

#endif // KF_INTERFACE_MAP_WINDOW_H
