#include <kf/platform/frame_schedule.h>

#include <algorithm>

namespace kf {

void FrameSchedule::frame_shown(std::uint64_t now_ns, std::uint64_t period_ns) {
    const std::uint64_t latest_ns = now_ns + period_ns;
    if (due_ns_ > now_ns) {
        due_ns_ = std::min(due_ns_, latest_ns);   // the period may be shorter than it was
        return;
    }
    due_ns_ += period_ns;
    if (due_ns_ <= now_ns)
        due_ns_ = latest_ns;
}

} // namespace kf
