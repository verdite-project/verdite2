#ifndef KF_PLATFORM_LOOK_LEAD_H
#define KF_PLATFORM_LOOK_LEAD_H
// The mouse's turn that the picture shown does not have yet, so the frames
// drawn between world updates can show it at once: what the mouse has moved
// since the update last took it, and what an update took whose picture is not
// drawn yet. Angles in the game's units, 4096 a turn, signed as the view's
// (left and down positive).
#include <kf/psx/sdk.h>
#include <kf/renderer/frontend.h>

#include <optional>

namespace kf {
struct LookTurn {
    int pitch = 0, yaw = 0;
};

class LookLead {
public:
    // The player's update took this much of the mouse's motion.
    void taken(LookTurn turn);
    // A picture is drawn, from camera if it is the world's. Returns how much of its turn
    // since the picture before the mouse gave it (GameFrame::look_applied).
    SVECTOR drawn(const std::optional<CameraPose> &camera);
    // What to turn the last picture by. waiting: the motion no update has taken.
    [[nodiscard]] SVECTOR pending(LookTurn waiting) const;
    // The mouse let go of the view.
    void clear();

private:
    LookTurn taken_;
    std::optional<SVECTOR> last_; // the last world picture's angles
};
} // namespace kf

#endif // KF_PLATFORM_LOOK_LEAD_H
