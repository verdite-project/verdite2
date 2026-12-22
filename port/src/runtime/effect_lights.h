#ifndef KF_RUNTIME_EFFECT_LIGHTS_H
#define KF_RUNTIME_EFFECT_LIGHTS_H
// The lights GAME's glowing effects cast on the world, from one update's picture to the next: the
// pieces of a bolt and its trail are one light, a light moves with its effect, and goes out over a
// moment once that is gone. Game thread.

#include "effect_glow.h"

#include <kf/renderer/frontend.h>

#include <array>
#include <vector>

namespace kf::psx {
class EffectLights {
public:
    // A glowing effect stands here in the picture being drawn, in world units.
    void seen(const Glow &glow, const std::array<float, 3> &place);
    // That picture is done, this long in the world's time after the one before: its lights, and
    // how each was in that one. At most most_point_lights.
    [[nodiscard]] std::vector<PointLight> finish(double seconds);
    // The next picture carries on from none.
    void forget();

private:
    // Effects close together, as one light at their middle.
    struct Cluster {
        std::array<float, 3> sum; // of their places
        std::array<float, 3> color;
        float brightness;
        int count;
        [[nodiscard]] std::array<float, 3> place() const;
    };
    struct Light {
        std::array<float, 3> place, color;
        float strength;       // full, before it goes out
        float shown;          // as last drawn: gone out part of the way, and flickering
        double out_for = 0;   // seconds since its effect was gone; 0: it is there
        int seed;             // its flicker's
    };
    static void merge_nearest(std::vector<Cluster> &clusters);
    [[nodiscard]] static const Light *continued(const Cluster &now, const std::vector<Light> &before);

    std::vector<Cluster> clusters_;
    std::vector<Light> lights_;
    double seconds_ = 0;
    int next_seed_ = 0;
};
} // namespace kf::psx

#endif // KF_RUNTIME_EFFECT_LIGHTS_H
