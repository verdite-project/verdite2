#ifndef KF_RENDERER_TEXTURES_H
#define KF_RENDERER_TEXTURES_H
// The console's video memory as the texels and palettes the game uploads:
// 1024 x 512 words of 15-bit colour. Knows no graphics API.

#include <kf/platform/types.h>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace kf {
// RGBA8, rows top first.
struct Image {
    u32 width = 0, height = 0;
    std::vector<u8> rgba;
};

enum class TextureFormat : u8 { Indexed4, Indexed8, Direct16 };
struct TextureSource {
    u16 x, y, palette_x, palette_y;
    TextureFormat format;
    bool operator==(const TextureSource &) const = default;
};
// Decodes a packed texture-page and palette selector pair.
TextureSource texture_source_from_selectors(u16 tpage, u16 clut);

// A rectangle of video memory, in words.
struct TextureArea {
    int x, y, width, height;
};
[[nodiscard]] bool areas_overlap(const TextureArea &a, const TextureArea &b);
// Whether what source decodes to depends on anything in area.
[[nodiscard]] bool texture_reads(const TextureSource &source, const TextureArea &area);

// Video memory as it was at one moment; the store writes on without changing it.
struct TextureWords {
    std::shared_ptr<const std::vector<u16>> words; // null: nothing yet
    std::uint64_t generation = 0;
};

// Game thread.
class TextureStore {
public:
    TextureStore();
    // words: row-major, width x height of them. The rectangle wraps at the edges, as the console's does.
    void write(const TextureArea &area, std::span<const u16> words);
    [[nodiscard]] std::vector<u16> read(const TextureArea &area) const;
    [[nodiscard]] TextureWords snapshot() const { return {words_, generation_}; }
    // What was written after one generation up to another; none when that is no longer known.
    [[nodiscard]] std::optional<std::vector<TextureArea>> changes(std::uint64_t after, std::uint64_t up_to) const;

private:
    struct Change {
        std::uint64_t generation;
        TextureArea area;
    };
    std::shared_ptr<std::vector<u16>> words_; // copied before a write while a snapshot holds it
    std::uint64_t generation_ = 0;
    std::deque<Change> changes_;
};

// One 256 x 256 texel page through its palette. A texel's transparency category
// goes in alpha: 0 transparent, 128 semi-transparent bit set, 255 opaque.
// False when words is not the whole of video memory.
[[nodiscard]] bool texture_decode(Image *image, TextureSource source, std::span<const u16> words);
} // namespace kf

#endif // KF_RENDERER_TEXTURES_H
