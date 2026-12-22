#ifndef KF_INTERFACE_MENU_INPUT_H
#define KF_INTERFACE_MENU_INPUT_H

// Keys, pad buttons and the left stick as a menu's inputs
// (verdite/menu_model.h), a direction held on the pad or the stick repeated.
// From Verdite1's port/ui/menu_input. Game thread.

#include <SDL3/SDL_events.h>
#include <verdite/menu_model.h>

#include <cstdint>
#include <optional>

namespace kf {
class MenuInputs {
public:
    // The input the event makes, if any. A key repeats by its own repeat, if its
    // press was seen here.
    [[nodiscard]] std::optional<verdite::MenuInput> take(const SDL_Event &event, std::uint64_t now_ms);
    // Each frame: a held direction again, once it is due.
    [[nodiscard]] std::optional<verdite::MenuInput> repeat(std::uint64_t now_ms);
    // Nothing held (the menu opened, or something else took the inputs).
    void reset();

private:
    std::optional<verdite::MenuInput> hold(verdite::MenuInput input, std::uint64_t now_ms);
    void let_go(verdite::MenuInput input);
    std::optional<verdite::MenuInput> stick(const SDL_GamepadAxisEvent &axis, std::uint64_t now_ms);

    std::optional<verdite::MenuInput> held_;
    std::uint64_t held_next_ms_ = 0;
    std::optional<verdite::MenuInput> stick_x_,
        stick_y_;                             // the stick's direction on each axis
    SDL_Scancode key_ = SDL_SCANCODE_UNKNOWN; // the last pressed
};
} // namespace kf

#endif // KF_INTERFACE_MENU_INPUT_H
