#ifndef KF_RENDERER_PROJECTION_H
#define KF_RENDERER_PROJECTION_H

namespace kf {
// How the game puts camera space on the picture.
struct Projection {
    float center_x = 160, center_y = 120; // in the original 320 columns
    float distance = 200;
};
} // namespace kf

#endif // KF_RENDERER_PROJECTION_H
