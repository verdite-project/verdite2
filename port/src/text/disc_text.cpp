#include <kf/text/disc_text.h>

#include <algorithm>
#include <limits>

namespace kf::text {
namespace {
// Little-endian; at and what follows it are in bytes.
u16 word_at(std::span<const u8> bytes, std::size_t at) { return static_cast<u16>(bytes[at] | (bytes[at + 1] << 8)); }
u32 long_at(std::span<const u8> bytes, std::size_t at) {
    return word_at(bytes, at) | (static_cast<u32>(word_at(bytes, at + 2)) << 16);
}

constexpr std::size_t block_header_bytes = 16; // the rectangle, twice
struct Block {
    int x, y, words, rows;
    std::span<const u8> pixels;
};
// The block at the front of bytes, or nothing at the end marker.
std::optional<Block> next_block(std::span<const u8> bytes) {
    if (bytes.size() < block_header_bytes || long_at(bytes, 0) != long_at(bytes, 8) ||
        long_at(bytes, 4) != long_at(bytes, 12))
        return std::nullopt;
    const Block block{word_at(bytes, 0), word_at(bytes, 2), word_at(bytes, 4), word_at(bytes, 6), {}};
    if (block.words == 0 || block.rows == 0 || block.words == 0xFFFF)
        return std::nullopt;
    const std::size_t size = 2 * static_cast<std::size_t>(block.words) * static_cast<std::size_t>(block.rows);
    if (bytes.size() - block_header_bytes < size)
        return std::nullopt;
    return Block{block.x, block.y, block.words, block.rows, bytes.subspan(block_header_bytes, size)};
}

constexpr int five_bits = 31;
} // namespace

std::optional<SectorRun> archive_extent(std::span<const u8> table, std::size_t entry) {
    if (table.size() < disc_sector_bytes || entry >= word_at(table, 0) || 2 + (2 * (entry + 2)) > disc_sector_bytes)
        return std::nullopt;
    const std::size_t first = word_at(table, 2 + (2 * entry)), end = word_at(table, 4 + (2 * entry));
    if (first >= end)
        return std::nullopt;
    return SectorRun{first, end - first};
}

Palette read_palette(std::span<const u8> bytes) {
    Palette palette{};
    for (std::size_t i = 0; i < std::min(palette.size(), bytes.size() / 2); ++i)
        palette[i] = word_at(bytes, 2 * i);
    return palette;
}

std::optional<TimLayout> tim_layout(std::span<const u8> tim) {
    constexpr u32 tim_id = 0x10, four_bit_with_palette = 8;
    constexpr std::size_t header = 8, part_header = 12, palette_bytes = 32;
    constexpr std::size_t image_at = header + part_header + palette_bytes;
    if (tim.size() < image_at + part_header || long_at(tim, 0) != tim_id || long_at(tim, 4) != four_bit_with_palette ||
        long_at(tim, header) != part_header + palette_bytes)
        return std::nullopt;
    const TimLayout layout{header + part_header, image_at + part_header, word_at(tim, image_at + 8) * 4,
                           word_at(tim, image_at + 10)};
    const std::size_t bytes = static_cast<std::size_t>(layout.width) * static_cast<std::size_t>(layout.height) / 2;
    if (bytes == 0 || tim.size() - layout.pixels_at < bytes)
        return std::nullopt;
    return layout;
}

std::vector<u8> archive_entry(std::span<const u8> archive, std::size_t entry) {
    const auto extent = archive_extent(archive, entry);
    if (!extent || (extent->first + extent->count) * disc_sector_bytes > archive.size())
        return {};
    const auto bytes = archive.subspan(extent->first * disc_sector_bytes, extent->count * disc_sector_bytes);
    return {bytes.begin(), bytes.end()};
}

std::optional<ByteRun> video_block_pixels(std::span<const u8> entry, int x, int y) {
    std::size_t at = 0;
    while (const auto block = next_block(entry.subspan(at))) {
        const bool is_palette = block->words == 16 && block->rows == 1;
        if (!is_palette && block->x == x && block->y == y)
            return ByteRun{at + block_header_bytes, block->pixels.size()};
        at += block_header_bytes + block->pixels.size();
    }
    return std::nullopt;
}

std::optional<IndexedImage> video_block(std::span<const u8> entry, int x, int y) {
    Palette palette{};
    while (const auto block = next_block(entry)) {
        if (block->words == static_cast<int>(palette.size()) && block->rows == 1)
            palette = read_palette(block->pixels);
        else if (block->x == x && block->y == y)
            return IndexedImage{block->words * 4, block->rows, unpack_pixels(block->pixels), palette};
        entry = entry.subspan(block_header_bytes + block->pixels.size());
    }
    return std::nullopt;
}

std::vector<u8> unpack_pixels(std::span<const u8> packed) {
    std::vector<u8> pixels;
    pixels.reserve(packed.size() * 2);
    for (const u8 pair : packed) {
        pixels.push_back(pair & 15);
        pixels.push_back(pair >> 4);
    }
    return pixels;
}

void pack_pixels(std::span<const u8> pixels, std::span<u8> packed) {
    const std::size_t count = std::min(pixels.size() / 2, packed.size());
    for (std::size_t i = 0; i < count; ++i)
        packed[i] = static_cast<u8>((pixels[2 * i] & 15) | (pixels[(2 * i) + 1] << 4));
}

Rgb rgb_of(u16 colour) {
    const auto channel = [colour](int shift) { return ((colour >> shift) & five_bits) * 255 / five_bits; };
    return {channel(0), channel(5), channel(10)};
}

double brightness_of(u16 colour) {
    const auto channel = [colour](int shift) { return (colour >> shift) & five_bits; };
    return ((channel(0) * 2) + (channel(5) * 5) + channel(10)) / 8.0;
}

u8 nearest_colour(const Palette &palette, const Rgb &colour) {
    std::size_t nearest = 1;
    int smallest = std::numeric_limits<int>::max();
    for (std::size_t i = 1; i < palette.size(); ++i) {
        const Rgb own = rgb_of(palette[i]);
        const int red = own.red - colour.red, green = own.green - colour.green, blue = own.blue - colour.blue;
        const int distance = (red * red) + (green * green) + (blue * blue);
        if (distance < smallest) {
            smallest = distance;
            nearest = i;
        }
    }
    return static_cast<u8>(nearest);
}
} // namespace kf::text
