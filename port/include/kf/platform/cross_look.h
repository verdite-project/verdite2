#ifndef KF_PLATFORM_CROSS_LOOK_H
#define KF_PLATFORM_CROSS_LOOK_H

// How Shortcuts' cards on the HUD answer the player: they fade when nothing has
// been pressed for a while, a card that changes pulses, and one whose press did
// nothing flashes red. main's CrossFeedback. No host calls, so it tests on its
// own; every time is the game clock's, in milliseconds.

#include <kf/platform/types.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace kf {
enum class Card : u8 { magic, hotkey, weapon, count };

struct CardLook {
    float brightness = 1;
    float opacity = 1;
    float red = 0; // the refusal's flash, 0 to 1
    int grow = 0;  // pixels larger a side
    bool operator==(const CardLook &) const = default;
};

class CrossLook {
public:
    void set_fades(bool fades) { fades_ = fades; }

    // A press, or anything else that means the player is looking.
    void wake(std::int64_t now_ms) { active_ms_ = now_ms; }
    // A press for card that did nothing.
    void refuse(Card card, std::int64_t now_ms);
    // What card shows, as a number that differs when it does: a change pulses it.
    void shows(Card card, std::uint64_t what, std::int64_t now_ms);
    // What the cards showed before is no news: a new game, or a loaded one.
    void forget() { shown_ = {}; }
    // The cross is about to be drawn. Away for a while, it comes back solid.
    void drawn(std::int64_t now_ms);

    [[nodiscard]] CardLook contents(Card card, std::int64_t now_ms) const;
    // The card's frame: only it carries the flash, and grows.
    [[nodiscard]] CardLook frame(Card card, std::int64_t now_ms) const;

private:
    template <typename T> using PerCard = std::array<T, static_cast<std::size_t>(Card::count)>;
    bool fades_ = true;
    std::int64_t active_ms_ = 0;
    std::optional<std::int64_t> drawn_ms_;
    PerCard<std::optional<std::int64_t>> pulse_ms_{}, flash_ms_{};
    PerCard<std::optional<std::uint64_t>> shown_{};
};
} // namespace kf

#endif // KF_PLATFORM_CROSS_LOOK_H
