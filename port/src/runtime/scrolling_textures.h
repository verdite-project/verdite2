#ifndef KF_RUNTIME_SCROLLING_TEXTURES_H
#define KF_RUNTIME_SCROLLING_TEXTURES_H
// The textures GAME scrolls (its floor items): water, lava, fire, some creatures' skins. Each update it
// writes each a few rows further down, wrapped, over the same rectangle of video memory.
// Game thread.

#include <kf/renderer/faces.h>
#include <kf/renderer/textures.h>

#include <optional>
#include <vector>

namespace kf::psx {
class ScrollingTextures {
public:
    // The texture in area moved this many rows down, for the picture about to be drawn.
    void moved(const TextureArea &area, int rows);
    // The picture is drawn: what moves next is another's.
    void picture_done();
    // The one source shows at texel (u, v) of its page; none if that texel is not one's.
    [[nodiscard]] std::optional<ScrollingTexture> at(const TextureSource &source, float u, float v) const;

private:
    struct Texture {
        TextureArea area;
        u8 rows; // since the last picture
    };
    std::vector<Texture> textures_; // every one that has moved
};

// GAME's.
ScrollingTextures &scrolling_textures();
} // namespace kf::psx

#endif // KF_RUNTIME_SCROLLING_TEXTURES_H
