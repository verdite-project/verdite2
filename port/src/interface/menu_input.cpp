#include "menu_input.h"

#include <SDL3/SDL_gamepad.h>

namespace kf {
namespace {
using verdite::MenuInput;
constexpr std::uint64_t repeat_first_ms = 350; // a held direction moves again after this
constexpr std::uint64_t repeat_next_ms = 85;   // then this often
constexpr Sint16 stick_push = 16000;           // the left stick past this is a direction

std::optional<MenuInput> key_input(const SDL_KeyboardEvent &key) {
    switch (key.scancode) {
    case SDL_SCANCODE_UP:
    case SDL_SCANCODE_W: return MenuInput::Up;
    case SDL_SCANCODE_DOWN:
    case SDL_SCANCODE_S: return MenuInput::Down;
    case SDL_SCANCODE_LEFT:
    case SDL_SCANCODE_A: return MenuInput::Left;
    case SDL_SCANCODE_RIGHT:
    case SDL_SCANCODE_D: return MenuInput::Right;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
    case SDL_SCANCODE_SPACE: return MenuInput::Confirm;
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_BACKSPACE: return MenuInput::Back;
    case SDL_SCANCODE_DELETE: return MenuInput::Clear;
    case SDL_SCANCODE_E:
    case SDL_SCANCODE_PAGEDOWN: return MenuInput::NextTab;
    case SDL_SCANCODE_Q:
    case SDL_SCANCODE_PAGEUP: return MenuInput::PreviousTab;
    case SDL_SCANCODE_TAB: return (key.mod & SDL_KMOD_SHIFT) != 0 ? MenuInput::PreviousTab : MenuInput::NextTab;
    default: return std::nullopt;
    }
}

std::optional<MenuInput> pad_input(Uint8 button) {
    switch (button) {
    case SDL_GAMEPAD_BUTTON_SOUTH: return MenuInput::Confirm;
    case SDL_GAMEPAD_BUTTON_EAST:
    case SDL_GAMEPAD_BUTTON_START: return MenuInput::Back;
    case SDL_GAMEPAD_BUTTON_WEST: return MenuInput::Clear;
    case SDL_GAMEPAD_BUTTON_DPAD_UP: return MenuInput::Up;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN: return MenuInput::Down;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT: return MenuInput::Left;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT: return MenuInput::Right;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER: return MenuInput::PreviousTab;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return MenuInput::NextTab;
    default: return std::nullopt;
    }
}

bool is_direction(MenuInput input) {
    return input == MenuInput::Up || input == MenuInput::Down || input == MenuInput::Left || input == MenuInput::Right;
}
} // namespace

std::optional<MenuInput> MenuInputs::take(const SDL_Event &event, std::uint64_t now_ms) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (event.key.repeat && event.key.scancode != key_)
            return std::nullopt;
        key_ = event.key.scancode;
        return key_input(event.key);
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
        const std::optional<MenuInput> input = pad_input(event.gbutton.button);
        return input && is_direction(*input) ? hold(*input, now_ms) : input;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (const std::optional<MenuInput> input = pad_input(event.gbutton.button))
            let_go(*input);
        return std::nullopt;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: return stick(event.gaxis, now_ms);
    default: return std::nullopt;
    }
}

std::optional<MenuInput> MenuInputs::repeat(std::uint64_t now_ms) {
    if (!held_ || now_ms < held_next_ms_)
        return std::nullopt;
    held_next_ms_ = now_ms + repeat_next_ms;
    return held_;
}

void MenuInputs::reset() { *this = {}; }

std::optional<MenuInput> MenuInputs::hold(MenuInput input, std::uint64_t now_ms) {
    held_ = input;
    held_next_ms_ = now_ms + repeat_first_ms;
    return input;
}

void MenuInputs::let_go(MenuInput input) {
    if (held_ == input)
        held_.reset();
}

// The left stick as the d-pad: a direction when pushed past stick_push.
std::optional<MenuInput> MenuInputs::stick(const SDL_GamepadAxisEvent &axis, std::uint64_t now_ms) {
    const bool across = axis.axis == SDL_GAMEPAD_AXIS_LEFTX;
    if (!across && axis.axis != SDL_GAMEPAD_AXIS_LEFTY)
        return std::nullopt;
    std::optional<MenuInput> &was = across ? stick_x_ : stick_y_;
    std::optional<MenuInput> now;
    if (axis.value > stick_push)
        now = across ? MenuInput::Right : MenuInput::Down;
    else if (axis.value < -stick_push)
        now = across ? MenuInput::Left : MenuInput::Up;
    if (now == was)
        return std::nullopt;
    if (was)
        let_go(*was);
    was = now;
    return now ? hold(*now, now_ms) : std::nullopt;
}
} // namespace kf
