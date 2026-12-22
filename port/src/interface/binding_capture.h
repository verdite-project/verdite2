#ifndef KF_INTERFACE_BINDING_CAPTURE_H
#define KF_INTERFACE_BINDING_CAPTURE_H

// Listening for the control a player wants in a binding's slot: the next key or
// mouse button, or the next gamepad button or trigger. It gives up after five
// seconds, so a player with only a pad is not stuck on a keyboard row. Escape
// gives up at once. Game thread.

#include <SDL3/SDL_events.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace kf {
class BindingCapture {
public:
    enum class Device : std::uint8_t { keyboard_and_mouse, gamepad };
    static constexpr std::uint64_t waits_ms = 5000;

    void listen(std::string_view row_id, std::size_t slot, Device device, std::uint64_t now_ms);
    void cancel() { waiting_.reset(); }
    [[nodiscard]] bool waiting() const { return waiting_.has_value(); }
    [[nodiscard]] bool waiting_for(std::string_view row_id, std::size_t slot) const;
    [[nodiscard]] int seconds_left(std::uint64_t now_ms) const;
    void give_up_when_due(std::uint64_t now_ms);

    struct Captured {
        std::string row_id;
        std::size_t slot;
        std::string control; // as key_bindings.h names it
    };
    // Every event, waiting or not: a trigger already pushed is no press.
    [[nodiscard]] std::optional<Captured> take(const SDL_Event &event);

private:
    struct Waiting {
        std::string row_id;
        std::size_t slot;
        Device device;
        std::uint64_t since_ms;
    };
    // The name of what the event presses on that device, or "".
    [[nodiscard]] static std::string control_in(const SDL_Event &event, Device device, bool trigger_pushed);
    bool trigger_went_down(const SDL_Event &event);

    std::optional<Waiting> waiting_;
    std::array<bool, 2> trigger_down_{};
};
} // namespace kf

#endif // KF_INTERFACE_BINDING_CAPTURE_H
