#include "binding_capture.h"

#include <kf/platform/bound_key.h>
#include <kf/platform/key_bindings.h>

#include <SDL3/SDL_gamepad.h>

#include <algorithm>
#include <utility>

namespace kf {
namespace {
constexpr Sint16 trigger_pushed_past = 16000;

// The port's own keys: bound, they would do both.
constexpr std::array<SDL_Scancode, 5> kept_keys = {SDL_SCANCODE_F1, SDL_SCANCODE_F2, SDL_SCANCODE_F4, SDL_SCANCODE_F8,
                                                  SDL_SCANCODE_F11};

std::string key_name(const SDL_KeyboardEvent &key) {
    if (key.repeat || std::ranges::find(kept_keys, key.scancode) != kept_keys.end())
        return {};
    return SDL_GetKeyName(bound_key(key.scancode));
}
} // namespace

void BindingCapture::listen(std::string_view row_id, std::size_t slot, Device device, std::uint64_t now_ms) {
    waiting_ = Waiting{std::string(row_id), slot, device, now_ms};
}

bool BindingCapture::waiting_for(std::string_view row_id, std::size_t slot) const {
    return waiting_ && waiting_->row_id == row_id && waiting_->slot == slot;
}

int BindingCapture::seconds_left(std::uint64_t now_ms) const {
    if (!waiting_)
        return 0;
    const std::uint64_t waited_ms = std::min(now_ms - waiting_->since_ms, waits_ms);
    return static_cast<int>((waits_ms - waited_ms + 999) / 1000);
}

void BindingCapture::give_up_when_due(std::uint64_t now_ms) {
    if (waiting_ && now_ms - waiting_->since_ms >= waits_ms)
        waiting_.reset();
}

std::optional<BindingCapture::Captured> BindingCapture::take(const SDL_Event &event) {
    const bool trigger_pushed = trigger_went_down(event);
    if (!waiting_)
        return std::nullopt;
    if (event.type == SDL_EVENT_KEY_DOWN && event.key.scancode == SDL_SCANCODE_ESCAPE) {
        waiting_.reset();
        return std::nullopt;
    }
    std::string control = control_in(event, waiting_->device, trigger_pushed);
    if (control.empty())
        return std::nullopt;
    Captured captured{std::move(waiting_->row_id), waiting_->slot, std::move(control)};
    waiting_.reset();
    return captured;
}

std::string BindingCapture::control_in(const SDL_Event &event, Device device, bool trigger_pushed) {
    if (device == Device::keyboard_and_mouse) {
        if (event.type == SDL_EVENT_KEY_DOWN)
            return key_name(event.key);
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
            return std::string(mouse_button_name(event.button.button));
        return {};
    }
    const char *name = nullptr;
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
        name = SDL_GetGamepadStringForButton(static_cast<SDL_GamepadButton>(event.gbutton.button));
    else if (trigger_pushed)
        name = SDL_GetGamepadStringForAxis(static_cast<SDL_GamepadAxis>(event.gaxis.axis));
    return name ? name : "";
}

bool BindingCapture::trigger_went_down(const SDL_Event &event) {
    if (event.type != SDL_EVENT_GAMEPAD_AXIS_MOTION)
        return false;
    const bool left = event.gaxis.axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER;
    if (!left && event.gaxis.axis != SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
        return false;
    const bool down = event.gaxis.value > trigger_pushed_past;
    return !std::exchange(trigger_down_[left ? 0 : 1], down) && down;
}
} // namespace kf
