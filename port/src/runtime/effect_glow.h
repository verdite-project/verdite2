#ifndef KF_RUNTIME_EFFECT_GLOW_H
#define KF_RUNTIME_EFFECT_GLOW_H
// Which of GAME's effects give off light, and of what colour: those whose model is mostly added
// to the picture, as it draws fire and magic. An arrow is solid, smoke averages, a darkening
// subtracts: none of them glows. Game thread. Knows neither GAME nor a graphics API.

#include <kf/renderer/faces.h>
#include <kf/renderer/textures.h>

#include <array>
#include <optional>
#include <span>

namespace kf::psx {
struct Glow {
    std::array<float, 3> color; // its brightest channel is 1
    float brightness;           // that channel's mean over what is added, 0..1
};

// A textured face of a model: what it is drawn from, how, and the texels it takes, both ends in.
struct GlowFace {
    TextureSource source;
    BlendMode blend;
    std::array<u8, 2> low, high;
};

// words: the whole of video memory. None: the model gives off no light.
[[nodiscard]] std::optional<Glow> glow_of(std::span<const GlowFace> faces, std::span<const u16> words);
} // namespace kf::psx

#endif // KF_RUNTIME_EFFECT_GLOW_H
