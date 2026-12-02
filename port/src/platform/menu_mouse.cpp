#include <kf/platform/menu_mouse.h>

#include <SDL3/SDL_mouse.h>

#include <algorithm>
#include <cmath>

namespace kf {
std::optional<Action> menu_mouse_button(u32 sdl_button) {
    switch (sdl_button) {
    case SDL_BUTTON_LEFT: return Action::pad_cross;
    case SDL_BUTTON_RIGHT: return Action::pad_circle;
    default: return std::nullopt;
    }
}

void WheelSteps::add(float notches) {
    if (!std::isfinite(notches))
        return;
    const float wanted = fraction_ + notches;
    const float whole = std::trunc(wanted);
    fraction_ = wanted - whole;
    // A turn the other way drops what was queued, as a reversed wheel means.
    if ((whole > 0 && queued_ < 0) || (whole < 0 && queued_ > 0))
        queued_ = 0;
    queued_ = std::clamp(queued_ + static_cast<int>(std::clamp(whole, -64.0f, 64.0f)), -most_queued, most_queued);
}

std::optional<Action> WheelSteps::held(std::uint64_t now_ns) {
    if (now_ns < phase_end_ns_)
        return pressing_;
    if (pressing_) { // the press is over: the gap
        pressing_.reset();
        phase_end_ns_ = now_ns + gap_ns;
        return std::nullopt;
    }
    if (queued_ == 0)
        return std::nullopt;
    pressing_ = queued_ > 0 ? Action::pad_up : Action::pad_down;
    queued_ += queued_ > 0 ? -1 : 1;
    phase_end_ns_ = now_ns + press_ns;
    return pressing_;
}

void WheelSteps::clear() { *this = WheelSteps(); }
} // namespace kf
