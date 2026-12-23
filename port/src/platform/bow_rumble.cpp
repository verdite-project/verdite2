#include <kf/platform/bow_rumble.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kf {
namespace {
constexpr std::uint64_t grain_ns = 28'000'000; // of the creak
constexpr float twang_decay_ns = 50'000'000;
constexpr RumbleWave nock{120, 0.2f, 400, 0.55f};

bool drawing(BowState bow) { return bow.held && !bow.loosed && bow.clock >= 0; }

// Held at full draw, trembling seven times a second.
RumbleWave strain(std::uint64_t now_ns) {
    constexpr std::uint64_t second_ns = 1'000'000'000;
    const float seconds = static_cast<float>(now_ns % second_ns) / static_cast<float>(second_ns);
    return {150, 0.3f + 0.07f * std::sin(seconds * 14 * std::numbers::pi_v<float>), 320, 0.1f};
}

RumbleWave twang(std::uint64_t since_ns, float power) {
    const float left = std::exp(-static_cast<float>(since_ns) / twang_decay_ns) * power;
    return {90, 0.75f * left, 520, 0.95f * left};
}
} // namespace

void BowRumble::update(BowState bow, std::uint64_t now_ns) {
    if (drawing(bow) && !drawing(bow_))
        nocked_ns_ = now_ns;
    if (bow.held && bow.loosed && drawing(bow_)) {
        loosed_ns_ = now_ns;
        twang_power_ = 0.35f + 0.65f * tension_;
    }
    if (drawing(bow))
        tension_ = static_cast<float>(std::min(bow.clock, full_draw)) / full_draw;
    bow_ = bow;
    updated_ns_ = now_ns;
}

std::optional<RumbleWave> BowRumble::wave(std::uint64_t now_ns) {
    if (!options_.enabled || now_ns - updated_ns_ > still_ns)
        return std::nullopt;
    if (drawing(bow_)) {
        if (now_ns - nocked_ns_ < nock_ns)
            return nock;
        return bow_.clock >= full_draw ? strain(now_ns) : creak(now_ns);
    }
    if (twang_power_ > 0 && now_ns - loosed_ns_ < twang_ns)
        return twang(now_ns - loosed_ns_, twang_power_);
    twang_power_ = 0;
    return std::nullopt;
}

RumbleWave BowRumble::creak(std::uint64_t now_ns) {
    if (now_ns - grain_ns_ >= grain_ns) {
        grain_ns_ = now_ns;
        grain_seed_ = grain_seed_ * 1103515245u + 12345u;
        grain_level_ = 0.7f + 0.6f * static_cast<float>(grain_seed_ >> 16 & 0xFF) / 255.0f;
    }
    return {70 + 80 * tension_, (0.12f + 0.3f * tension_) * grain_level_, 170 + 180 * tension_,
            0.04f + 0.14f * tension_};
}
} // namespace kf
