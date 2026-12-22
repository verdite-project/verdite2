#ifndef KF_PLATFORM_MENU_MOUSE_H
#define KF_PLATFORM_MENU_MOUSE_H

// The mouse on the screens with no rows to point at (the title, a message, a
// map; menu_pointer.h has the rest), while it is not the view: the left button
// confirms as Cross, the right backs out as Circle, and each wheel notch is a
// short Up or Down press. The game's list steppers do not edge-detect, so a
// notch is a press of press_ns and then a gap of gap_ns before the next one; a
// trackpad's fractions of a notch add up.
// Host thread (the one that owns SDL's events).

#include <kf/platform/controls.h>
#include <kf/platform/types.h>

#include <cstdint>
#include <optional>

namespace kf {
// The pad button a mouse button stands for in the menus, if any (SDL_BUTTON_*).
std::optional<Action> menu_mouse_button(u32 sdl_button);

class WheelSteps {
public:
    static constexpr std::uint64_t press_ns = 100'000'000;
    static constexpr std::uint64_t gap_ns = 60'000'000;
    static constexpr int most_queued = 4; // notches beyond these are dropped

    // Wheel motion in notches, away from the player (scroll up) positive.
    void add(float notches);
    // The direction to hold at now_ns, Up or Down; empty between presses.
    std::optional<Action> held(std::uint64_t now_ns);
    void clear();

private:
    float fraction_ = 0.0f;
    int queued_ = 0; // signed: positive steps Up
    std::optional<Action> pressing_;
    std::uint64_t phase_end_ns_ = 0;
};
} // namespace kf

#endif // KF_PLATFORM_MENU_MOUSE_H
