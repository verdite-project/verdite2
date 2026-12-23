#ifndef KF_PLATFORM_CARD_ICON_H
#define KF_PLATFORM_CARD_ICON_H

// The port's icon: the one a King's Field save shows in the console's memory
// card browser, read off the player's own disc, as main's. The port ships no
// picture of its own. No SDL, so it tests on its own.

#include <kf/platform/disc_image.h>
#include <kf/platform/types.h>

#include <array>
#include <optional>
#include <span>
#include <vector>

namespace kf {
class CardIcon {
public:
    static constexpr int side_px = 16;
    static constexpr int frame_count = 3; // of its animation, a one-pixel bob
    static constexpr std::size_t palette_bytes = 32;
    static constexpr std::size_t row_bytes = 8; // of one frame, two pixels a byte
    static constexpr std::size_t pixel_bytes = row_bytes * frame_count * side_px;

    // The console's palette of sixteen and the frames, stored a row at a time:
    // the first frame's row, then the second's. frame is 0 to 2.
    CardIcon(std::span<const u8, palette_bytes> palette, std::span<const u8, pixel_bytes> pixels, int frame);

    // side_px * times square, RGBA, four bytes a pixel: whole multiples, unfiltered.
    [[nodiscard]] std::vector<u8> enlarged(int times) const;

private:
    std::array<std::array<u8, 4>, std::size_t{side_px} * side_px> pixels_{};
};

// Nothing when the disc has none where it is looked for.
[[nodiscard]] std::optional<CardIcon> card_icon_on(const DiscImage &disc, int frame);

// The icon as a Windows .ico file, in the sizes Explorer draws.
[[nodiscard]] std::vector<u8> windows_icon_file(const CardIcon &icon);
} // namespace kf

#endif // KF_PLATFORM_CARD_ICON_H
