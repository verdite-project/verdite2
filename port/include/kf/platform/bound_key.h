#ifndef KF_PLATFORM_BOUND_KEY_H
#define KF_PLATFORM_BOUND_KEY_H

// The keycode a key is bound by: letters by their place on a QWERTY keyboard,
// whatever the player's layout, so WASD is one block everywhere; the rest by
// what the layout has there.

#include <SDL3/SDL_keyboard.h>

namespace kf {
inline SDL_Keycode bound_key(SDL_Scancode place) {
    if (place >= SDL_SCANCODE_A && place <= SDL_SCANCODE_Z)
        return SDLK_A + static_cast<SDL_Keycode>(place - SDL_SCANCODE_A);
    return SDL_GetKeyFromScancode(place, SDL_KMOD_NONE, false);
}
} // namespace kf

#endif // KF_PLATFORM_BOUND_KEY_H
