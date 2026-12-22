#ifndef KF_PLATFORM_INTERFACE_OPTIONS_H
#define KF_PLATFORM_INTERFACE_OPTIONS_H

// The interface's settings (kf/platform/interface.h), apart so what only reads settings needs no SDL.

namespace kf {
struct InterfaceOptions {
    float scale = 1.0f;    // interface.scale: every window's size, 0.5 to 3
    bool show_fps = false; // interface.show_fps: pictures shown a second, top left
    int setup_seen = 0;    // interface.setup_seen: the setup's version last finished or skipped
};
} // namespace kf

#endif // KF_PLATFORM_INTERFACE_OPTIONS_H
