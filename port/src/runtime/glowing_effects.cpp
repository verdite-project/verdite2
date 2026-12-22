#include "glowing_effects.h"

#include <kf/renderer/frontend.h>

#include <algorithm>

namespace kf::psx {
namespace {
constexpr double vblanks_a_second = 60;
// A model or its texture can be another in the next area: each is measured again this often.
constexpr int pictures_known_for = 150;

GlowFace measured_face(const KfEffectFace &face) {
    GlowFace out{texture_source_from_selectors(face.tpage, face.clut),
                 face.see_through ? blend_from_page_selector(face.tpage) : BlendMode::opaque, {255, 255}, {0, 0}};
    for (std::size_t i = 0; i < face.count; ++i)
        for (std::size_t axis = 0; axis < 2; ++axis) {
            out.low[axis] = std::min(out.low[axis], face.uv[i][axis]);
            out.high[axis] = std::max(out.high[axis], face.uv[i][axis]);
        }
    return out;
}
} // namespace

void GlowingEffects::set_enabled(bool enabled) {
    if (!enabled)
        forget();
    enabled_ = enabled;
}

std::optional<Glow> GlowingEffects::glow(const KfEffectLooks &looks) {
    const Key key = {looks.model, looks.clip, looks.render_mode};
    if (const auto found = known_.find(key); found != known_.end())
        return found->second;
    std::vector<GlowFace> faces;
    const auto visit = [](const KfEffectFace *face, void *context) {
        static_cast<std::vector<GlowFace> *>(context)->push_back(measured_face(*face));
    };
    if (kf_game_each_effect_face(looks, visit, &faces) == 0)
        return std::nullopt; // still being loaded
    const TextureWords textures = renderer_textures().snapshot();
    if (!textures.words)
        return std::nullopt;
    return known_[key] = glow_of(faces, *textures.words);
}

void GlowingEffects::seen(const KfEffectLooks &looks, const std::array<float, 3> &place) {
    if (!enabled_)
        return;
    if (const std::optional<Glow> found = glow(looks))
        lights_.seen(*found, place);
}

std::vector<PointLight> GlowingEffects::finish_picture() {
    if (!enabled_)
        return {};
    if (++known_pictures_ >= pictures_known_for) {
        known_pictures_ = 0;
        known_.clear();
    }
    return lights_.finish(kf_hook_update_vblanks() / vblanks_a_second);
}

void GlowingEffects::forget() {
    known_.clear();
    lights_.forget();
}

GlowingEffects &glowing_effects() {
    static GlowingEffects of_game;
    return of_game;
}
} // namespace kf::psx

extern "C" void kf_hook_effect_seen(KfEffectLooks looks, int x, int y, int z) {
    kf::psx::glowing_effects().seen(looks, {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)});
}
