#include <kf/platform/bow_rumble.h>

#include <algorithm>
#include <cmath>

namespace kf {
namespace {
u16 motor(float strength) { return static_cast<u16>(std::lround(std::clamp(strength, 0.0f, 1.0f) * 65535.0f)); }

bool drawing(BowState bow) { return bow.held && !bow.loosed && bow.clock >= 0; }
} // namespace

Rumble BowRumble::update(BowState bow, std::uint64_t now_ns) {
    if (!options_.enabled) {
        last_ = bow;
        return {};
    }
    if (drawing(bow) && !drawing(last_)) { // nocked
        click_until_ns_ = now_ns + click_ns;
        drawn_clock_ = 0;
    }
    if (drawing(bow))
        drawn_clock_ = std::max(drawn_clock_, bow.clock);
    if (bow.held && bow.loosed && !last_.loosed && drawing(last_)) { // loosed
        twang_start_ns_ = now_ns;
        twang_strength_ = static_cast<float>(drawn_clock_) / full_draw;
    }
    last_ = bow;

    Rumble rumble;
    if (twang_strength_ > 0.0f && now_ns - twang_start_ns_ < twang_ns) {
        const float left = 1.0f - static_cast<float>(now_ns - twang_start_ns_) / twang_ns;
        rumble.low = motor(twang_strength_ * left);
        rumble.high = motor(twang_strength_ * left * 0.8f);
        return rumble;
    }
    twang_strength_ = 0.0f;
    if (now_ns < click_until_ns_)
        return {motor(0.0f), motor(0.5f)};
    if (!drawing(bow))
        return rumble;
    const float tension = static_cast<float>(std::min(bow.clock, full_draw)) / full_draw;
    if (bow.clock >= full_draw) {
        // The strain, trembling twice a second.
        const float tremble = 0.5f + 0.5f * std::sin(static_cast<float>(now_ns % 500'000'000) * 1.2566371e-8f);
        return {motor(0.25f + 0.15f * tremble), motor(0.1f)};
    }
    return {motor(0.05f), motor(0.08f + 0.22f * tension)}; // the creak
}
} // namespace kf
