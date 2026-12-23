#include <kf/platform/card_icon.h>

#include <algorithm>

namespace kf {
namespace {
// The archive holds the palette and the pixels; GAME.EXE has the palette again,
// among what it builds a save's header from, and so tells where they are if
// another mastering moved them.
constexpr const char *archive_path = "CD/COM/FDAT.T", *program_path = "GAME.EXE";
constexpr u32 in_archive = 0x14D210, in_program = 0x56DB4; // the palette
constexpr std::size_t pixels_after = 0x30;                 // the palette's start
constexpr std::size_t icon_bytes = pixels_after + CardIcon::pixel_bytes;
// The first colour is the background, blank in one copy and not in the other.
constexpr std::size_t colour_bytes = 2;

// count bytes of a file from offset on; fewer when it is shorter or cannot be read.
std::vector<u8> read_part(const DiscImage &disc, const DiscFile &file, u32 offset, std::size_t count) {
    std::vector<u8> read;
    std::array<u8, disc_data_bytes> sector{};
    std::size_t skip = offset % disc_data_bytes;
    for (u32 at = offset / disc_data_bytes; read.size() < count && at < file.sectors(); ++at) {
        if (!disc.read_data(file.lba + at, sector))
            break;
        const std::size_t taken = std::min(sector.size() - skip, count - read.size());
        const auto from = sector.begin() + static_cast<std::ptrdiff_t>(skip);
        read.insert(read.end(), from, from + static_cast<std::ptrdiff_t>(taken));
        skip = 0;
    }
    return read;
}

bool same_colours(std::span<const u8> bytes, std::span<const u8> palette) {
    return bytes.size() >= palette.size() &&
           std::ranges::equal(bytes.subspan(colour_bytes, palette.size() - colour_bytes),
                              palette.subspan(colour_bytes));
}

// The icon's bytes in the archive; fewer than icon_bytes when it is not there.
std::vector<u8> find_icon(const DiscImage &disc, const DiscFile &archive, std::span<const u8> palette) {
    std::vector<u8> icon = read_part(disc, archive, in_archive, icon_bytes);
    if (same_colours(icon, palette))
        return icon;
    const std::vector<u8> whole = disc.read_file(archive_path);
    const auto found = std::ranges::search(whole, palette.subspan(colour_bytes));
    const auto colours_at = static_cast<std::size_t>(found.begin() - whole.begin());
    if (found.empty() || colours_at < colour_bytes || whole.size() - (colours_at - colour_bytes) < icon_bytes)
        return {};
    const auto start = found.begin() - static_cast<std::ptrdiff_t>(colour_bytes);
    return {start, start + static_cast<std::ptrdiff_t>(icon_bytes)};
}
} // namespace

CardIcon::CardIcon(std::span<const u8, palette_bytes> palette, std::span<const u8, pixel_bytes> pixels, int frame) {
    const auto of_frame = static_cast<std::size_t>(std::clamp(frame, 0, frame_count - 1));
    constexpr std::size_t side = side_px;
    for (std::size_t at = 0; at < pixels_.size(); ++at) {
        const std::size_t row = at / side, column = at % side;
        const u8 pair = pixels[(row * frame_count + of_frame) * row_bytes + column / 2];
        const std::size_t index = column % 2 == 0 ? pair & 0xFu : pair >> 4;
        const unsigned colour = palette[index * 2] | palette[index * 2 + 1] << 8;
        const auto channel = [colour](unsigned shift) { return static_cast<u8>((colour >> shift & 31u) * 255 / 31); };
        pixels_[at] = {channel(0), channel(5), channel(10), static_cast<u8>(index == 0 ? 0 : 255)};
    }
}

std::vector<u8> CardIcon::enlarged(int times) const {
    const auto scale = static_cast<std::size_t>(std::max(times, 1));
    const std::size_t side = side_px * scale;
    std::vector<u8> picture;
    picture.reserve(side * side * 4);
    for (std::size_t y = 0; y < side; ++y)
        for (std::size_t x = 0; x < side; ++x) {
            const auto &pixel = pixels_[y / scale * side_px + x / scale];
            picture.insert(picture.end(), pixel.begin(), pixel.end());
        }
    return picture;
}

std::optional<CardIcon> card_icon_on(const DiscImage &disc, int frame) {
    const auto program = disc.find(program_path), archive = disc.find(archive_path);
    if (!program || !archive)
        return std::nullopt;
    const std::vector<u8> palette = read_part(disc, *program, in_program, CardIcon::palette_bytes);
    if (palette.size() < CardIcon::palette_bytes)
        return std::nullopt;
    const std::vector<u8> icon = find_icon(disc, *archive, palette);
    if (icon.size() < icon_bytes)
        return std::nullopt;
    const std::span<const u8> bytes(icon);
    return CardIcon(bytes.first<CardIcon::palette_bytes>(), bytes.subspan<pixels_after, CardIcon::pixel_bytes>(),
                    frame);
}
} // namespace kf
