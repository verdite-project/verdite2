#ifndef KF_RUNTIME_GLOWING_EFFECTS_H
#define KF_RUNTIME_GLOWING_EFFECTS_H
// The lights of the effects GAME draws: which of them glow, by their models (effect_glow.h), and
// where their lights are (effect_lights.h). Game thread.

#include "effect_glow.h"
#include "effect_lights.h"

#include <kf/platform/game_hooks.h>

#include <map>
#include <optional>
#include <tuple>
#include <vector>

namespace kf::psx {
class GlowingEffects {
public:
    // Off, there are no lights.
    void set_enabled(bool enabled);
    void seen(const KfEffectLooks &looks, const std::array<float, 3> &place);
    // The world's picture is done: its lights.
    [[nodiscard]] std::vector<PointLight> finish_picture();
    // The game before was another.
    void forget();

private:
    using Key = std::tuple<unsigned char, unsigned char, unsigned char>;
    [[nodiscard]] std::optional<Glow> glow(const KfEffectLooks &looks);

    bool enabled_ = false;
    std::map<Key, std::optional<Glow>> known_; // for as long as known_pictures_ allows
    int known_pictures_ = 0;
    EffectLights lights_;
};

// GAME's.
GlowingEffects &glowing_effects();
} // namespace kf::psx

#endif // KF_RUNTIME_GLOWING_EFFECTS_H
