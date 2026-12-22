#include "notices.h"

#include <algorithm>

namespace kf {
namespace {
// Fast at first, then settling, as main's.
float eased(float share) {
    const float left = 1.0f - std::clamp(share, 0.0f, 1.0f);
    return 1.0f - left * left * left;
}

float place_at(std::uint64_t age_ms) {
    if (age_ms < Notices::stay_ms)
        return eased(static_cast<float>(age_ms) / static_cast<float>(Notices::slide_in_ms));
    return 1.0f - eased(static_cast<float>(age_ms - Notices::stay_ms) / static_cast<float>(Notices::slide_out_ms));
}
} // namespace

void Notices::add(std::string_view text, std::uint64_t now_ms) {
    if (text.empty())
        return;
    if (notices_.size() == most)
        notices_.erase(notices_.begin());
    notices_.push_back({std::string(text), now_ms});
}

std::vector<Notices::Shown> Notices::at(std::uint64_t now_ms) {
    std::erase_if(notices_, [now_ms](const Notice &each) { return now_ms - each.since_ms >= stay_ms + slide_out_ms; });
    std::vector<Shown> shown;
    shown.reserve(notices_.size());
    for (const Notice &each : notices_)
        shown.push_back({each.text, place_at(now_ms - each.since_ms)});
    return shown;
}
} // namespace kf
