#include "scrolling_textures.h"

#include <algorithm>

namespace kf::psx {
namespace {
constexpr int page_texels = 256;

int texels_a_word(TextureFormat format) {
    switch (format) {
    case TextureFormat::Indexed4: return 4;
    case TextureFormat::Indexed8: return 2;
    case TextureFormat::Direct16: return 1;
    }
    return 1;
}
} // namespace

void ScrollingTextures::moved(const TextureArea &area, int rows) {
    if (area.width <= 0 || rows <= 0 || rows >= area.height || area.height > page_texels)
        return;
    const auto known = std::ranges::find_if(textures_, [&](const Texture &one) {
        return one.area.x == area.x && one.area.y == area.y && one.area.width == area.width && one.area.height == area.height;
    });
    if (known != textures_.end())
        known->rows = static_cast<u8>(rows);
    else
        textures_.push_back({area, static_cast<u8>(rows)});
}

void ScrollingTextures::picture_done() {
    for (Texture &one : textures_)
        one.rows = 0;
}

std::optional<ScrollingTexture> ScrollingTextures::at(const TextureSource &source, float u, float v) const {
    const int per_word = texels_a_word(source.format);
    for (const Texture &one : textures_) {
        const int x = (one.area.x - source.x) * per_word, y = one.area.y - source.y;
        const int width = one.area.width * per_word, height = one.area.height;
        if (x < 0 || y < 0 || x + width > page_texels || y + height > page_texels)
            continue;
        if (u < static_cast<float>(x) || u >= static_cast<float>(x + width) || v < static_cast<float>(y) ||
            v >= static_cast<float>(y + height))
            continue;
        return ScrollingTexture{static_cast<u8>(x), static_cast<u8>(y), static_cast<u16>(width), static_cast<u16>(height),
                                one.rows};
    }
    return std::nullopt;
}

ScrollingTextures &scrolling_textures() {
    static ScrollingTextures textures;
    return textures;
}
} // namespace kf::psx
