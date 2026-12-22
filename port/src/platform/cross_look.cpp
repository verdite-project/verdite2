#include <kf/platform/cross_look.h>

#include <algorithm>
#include <utility>

namespace kf {
namespace {
constexpr std::int64_t idle_ms = 4000, fade_ms = 800, absent_ms = 1000, pulse_ms = 150, flash_ms = 250;
constexpr float idle_opacity = 0.25f, pulse_gain = 0.5f;

constexpr std::size_t index(Card card) { return static_cast<std::size_t>(card); }

// 1 as it happens, down to 0 once length has passed since.
float left_of(const std::optional<std::int64_t> &happened, std::int64_t length, std::int64_t now) {
    if (!happened || now < *happened || now - *happened >= length)
        return 0;
    return 1 - static_cast<float>(now - *happened) / static_cast<float>(length);
}
} // namespace

void CrossLook::refuse(Card card, std::int64_t now_ms) {
    flash_ms_[index(card)] = now_ms;
    wake(now_ms);
}

void CrossLook::shows(Card card, std::uint64_t what, std::int64_t now_ms) {
    const auto before = std::exchange(shown_[index(card)], what);
    if (!before || *before == what)
        return;
    pulse_ms_[index(card)] = now_ms;
    wake(now_ms);
}

void CrossLook::drawn(std::int64_t now_ms) {
    if (!drawn_ms_ || now_ms - *drawn_ms_ > absent_ms)
        wake(now_ms);
    drawn_ms_ = now_ms;
}

CardLook CrossLook::contents(Card card, std::int64_t now_ms) const {
    CardLook look;
    const std::int64_t idle = now_ms - active_ms_ - idle_ms;
    if (fades_ && idle > 0) {
        const float gone = std::min(1.0f, static_cast<float>(idle) / static_cast<float>(fade_ms));
        const float eased = gone * gone * (3 - 2 * gone);
        look.opacity = 1 + (idle_opacity - 1) * eased;
    }
    look.brightness = 1 + pulse_gain * left_of(pulse_ms_[index(card)], pulse_ms, now_ms);
    return look;
}

CardLook CrossLook::frame(Card card, std::int64_t now_ms) const {
    CardLook look = contents(card, now_ms);
    look.red = left_of(flash_ms_[index(card)], flash_ms, now_ms);
    look.grow = left_of(pulse_ms_[index(card)], pulse_ms, now_ms) > 0.5f ? 1 : 0;
    return look;
}
} // namespace kf
