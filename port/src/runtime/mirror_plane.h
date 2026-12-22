#ifndef KF_RUNTIME_MIRROR_PLANE_H
#define KF_RUNTIME_MIRROR_PLANE_H
// The height of the water that is reflected in: the level water that takes up most of the
// picture. Kept from picture to picture while it still has a fair share, so two pools do not take turns.

#include <kf/renderer/faces.h>

#include <map>
#include <optional>
#include <span>

namespace kf::psx {
class MirrorPlane {
public:
    // A water face of the next picture, and how high each of its corners rests in the world.
    void add(const DrawFace &face, std::span<const float> heights);
    // The picture's faces are all added: the water's height in the world, none with no water in view.
    std::optional<float> choose();
    // As last chosen.
    [[nodiscard]] std::optional<float> height() const { return height_; }

private:
    struct Band {
        double area = 0, height_sum = 0;
    };
    std::map<int, Band> bands_;
    std::optional<float> height_;
};
} // namespace kf::psx

#endif // KF_RUNTIME_MIRROR_PLANE_H
