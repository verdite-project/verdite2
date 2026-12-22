#include "effect_glow.h"

#include <kf/renderer/constants.h>

#include <algorithm>
#include <cstddef>

namespace kf::psx {
namespace {
// main's, as judged there (its ProjectileLights).
constexpr float least_brightness = 0.2f;
constexpr double least_added = 0.5; // of a model's texels

constexpr std::size_t page_side = 256;

bool adds(BlendMode blend) { return blend == BlendMode::add || blend == BlendMode::add_quarter; }

struct TexelSum {
    std::array<double, 3> color{};
    std::size_t count = 0;

    void take(const GlowFace &face, const Image &page) {
        for (std::size_t v = face.low[1]; v <= face.high[1]; ++v)
            for (std::size_t u = face.low[0]; u <= face.high[0]; ++u) {
                const auto texel = std::span(page.rgba).subspan((v * page_side + u) * 4, 4);
                if (texel[3] == 0)
                    continue;
                for (std::size_t c = 0; c < color.size(); ++c)
                    color[c] += texel[c] / 255.0;
                ++count;
            }
    }
};
} // namespace

std::optional<Glow> glow_of(std::span<const GlowFace> faces, std::span<const u16> words) {
    double texels = 0, added = 0;
    TexelSum sum;
    std::optional<TextureSource> decoded;
    Image page;
    for (const GlowFace &face : faces) {
        const double area = (face.high[0] - face.low[0] + 1.0) * (face.high[1] - face.low[1] + 1.0);
        texels += area;
        if (!adds(face.blend))
            continue;
        added += area;
        if (decoded != face.source) {
            if (!texture_decode(&page, face.source, words))
                return std::nullopt;
            decoded = face.source;
        }
        sum.take(face, page);
    }
    if (sum.count == 0 || added < least_added * texels)
        return std::nullopt;
    std::array<float, 3> mean{};
    for (std::size_t c = 0; c < mean.size(); ++c)
        mean[c] = static_cast<float>(sum.color[c] / static_cast<double>(sum.count));
    const float brightest = std::ranges::max(mean);
    if (brightest < least_brightness)
        return std::nullopt;
    for (float &channel : mean)
        channel /= brightest;
    return Glow{mean, brightest};
}
} // namespace kf::psx
