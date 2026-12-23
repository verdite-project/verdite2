#ifndef KF_TEXT_DISC_TEXT_H
#define KF_TEXT_DISC_TEXT_H

// The game's lettering as its disc has it: archives (COM\TALK.T, ITEM.T,
// FDAT.T), message pictures (4-bit TIMs) and the video-memory blocks that hold
// the menu font and the short messages. Bytes from a disc: every offset is
// checked, and what does not add up is nothing.

#include <kf/platform/types.h>

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace kf::text {
using Palette = std::array<u16, 16>; // 15-bit colours, red lowest

// One byte a pixel, a palette index.
struct IndexedImage {
    int width = 0;
    int height = 0;
    std::vector<u8> pixels;
    Palette palette{};

    // x and y are inside the image.
    [[nodiscard]] u8 &at(int x, int y) { return pixels[(static_cast<std::size_t>(y) * width) + x]; }
    [[nodiscard]] u8 at(int x, int y) const { return pixels[(static_cast<std::size_t>(y) * width) + x]; }
};

inline constexpr std::size_t disc_sector_bytes = 2048;
// An archive starts with its table: a count, then count + 1 start sectors.
struct SectorRun {
    std::size_t first = 0; // from the archive's own first sector
    std::size_t count = 0;
};
// Where an entry's sectors are, from the archive's first sector; nothing when
// there is no such entry or it is empty.
[[nodiscard]] std::optional<SectorRun> archive_extent(std::span<const u8> table, std::size_t entry);
// An entry of a whole archive; empty when there is none or it is not all there.
[[nodiscard]] std::vector<u8> archive_entry(std::span<const u8> archive, std::size_t entry);

// The sixteen colours at the front of bytes; black past their end.
[[nodiscard]] Palette read_palette(std::span<const u8> bytes);

// Where a 4-bit TIM with one 16-colour palette keeps its two parts.
struct TimLayout {
    std::size_t palette_at = 0;
    std::size_t pixels_at = 0;
    int width = 0;
    int height = 0;
};
[[nodiscard]] std::optional<TimLayout> tim_layout(std::span<const u8> tim);

// A block of FDAT entry 47 (the pages GAME uploads once an area) by its place
// in video memory, as a 4-bit image with the palette uploaded before it.
inline constexpr std::size_t shared_pages_entry = 47;
[[nodiscard]] std::optional<IndexedImage> video_block(std::span<const u8> entry, int x, int y);
// Where the block's packed pixels are in the entry.
struct ByteRun {
    std::size_t first = 0;
    std::size_t count = 0;
};
[[nodiscard]] std::optional<ByteRun> video_block_pixels(std::span<const u8> entry, int x, int y);

// 4-bit pixels, the left one low, to and from one byte each.
[[nodiscard]] std::vector<u8> unpack_pixels(std::span<const u8> packed);
void pack_pixels(std::span<const u8> pixels, std::span<u8> packed);

struct Rgb {
    int red, green, blue; // 0 to 255
};
[[nodiscard]] Rgb rgb_of(u16 colour);
[[nodiscard]] double brightness_of(u16 colour);
// The palette's nearest colour, never entry 0.
[[nodiscard]] u8 nearest_colour(const Palette &palette, const Rgb &colour);
} // namespace kf::text

#endif // KF_TEXT_DISC_TEXT_H
