#include <kf/platform/preview_drag.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace kf {
void PreviewDrag::drawn(MenuRect box, std::uint64_t now_ns) {
    const auto width = static_cast<float>(box.width), height = static_cast<float>(box.height);
    centre_ = {static_cast<float>(box.x) + width / 2, static_cast<float>(box.y) + height / 2};
    half_px_ = std::max({half_px_, width / 2, height / 2});
    drawn_ns_ = now_ns;
}

void PreviewDrag::forget() { *this = {}; }

bool PreviewDrag::press(MenuPoint at, std::uint64_t now_ns) {
    if (half_px_ <= 0 || now_ns - drawn_ns_ > stale_ns)
        return false;
    const float reach = half_px_ + slack_px;
    if (std::abs(at.x - centre_.x) > reach || std::abs(at.y - centre_.y) > reach)
        return false;
    held_ = true;
    at_ = at;
    return true;
}

void PreviewDrag::move(MenuPoint at) {
    if (!held_)
        return;
    turn_.right += (at.x - at_.x) * units_per_px;
    turn_.down += (at.y - at_.y) * units_per_px;
    at_ = at;
}

MouseTurn PreviewDrag::take_turn() { return std::exchange(turn_, {}); }
} // namespace kf
