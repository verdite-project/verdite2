#ifndef KF_PLATFORM_FRAME_SCHEDULE_H
#define KF_PLATFORM_FRAME_SCHEDULE_H
// When the next of the frames shown between updates is due, on the game clock.
#include <cstdint>

namespace kf {

class FrameSchedule {
public:
    std::uint64_t due_ns() const { return due_ns_; }
    // A frame was shown at now_ns. The next is due one period after this one was due, so a late frame
    // does not push the rest back. A frame shown before it was due (the game held, its clock stopped;
    // the window exposed) leaves the schedule alone.
    void frame_shown(std::uint64_t now_ns, std::uint64_t period_ns);

private:
    std::uint64_t due_ns_ = 0;   // never more than one period past the last frame shown
};

} // namespace kf

#endif // KF_PLATFORM_FRAME_SCHEDULE_H
