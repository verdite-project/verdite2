#ifndef KF_PLATFORM_ICON_POSE_H
#define KF_PLATFORM_ICON_POSE_H

// How an item's own model is posed in a card of the HUD, large and cropped by the
// card rather than shrunk to fit it: a weapon along the card's diagonal with the
// flat of its blade to the eye, anything else turned to show the most of itself.
// main's HandsIcons. No host calls, so it tests on its own.

#include <kf/platform/types.h>

#include <array>
#include <span>

namespace kf {
struct ModelPoint {
    int x, y, z;
};
using TurnMatrix = std::array<int, 9>; // rows; 4096 is 1

struct IconPose {
    TurnMatrix turn;
    double scale;            // model units to pixels
    double focus_x, focus_y; // the turned model's point, in its units,
    double at_x, at_y;       // and where in the card it goes, in pixels from the card's middle
};

// The end of a weapon that names it, which stays in the card while the other runs off it.
enum class NamingEnd : u8 {
    guard, // a blade's: bottom left
    head,  // a mace's, a hammer's, an axe's: top right
};

// points: the model's corners, not empty. width, height: the card's inside, in pixels.
[[nodiscard]] IconPose weapon_pose(std::span<const ModelPoint> points, double width, double height, NamingEnd end);
[[nodiscard]] IconPose item_pose(std::span<const ModelPoint> points, double width, double height);

[[nodiscard]] TurnMatrix product(const TurnMatrix &a, const TurnMatrix &b);
} // namespace kf

#endif // KF_PLATFORM_ICON_POSE_H
