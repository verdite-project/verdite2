#include "picture_ring_size.h"

#include <algorithm>
#include <cmath>

namespace kf {
namespace {
constexpr std::uint64_t mebibyte = std::uint64_t{1} << 20;
constexpr std::uint64_t most_budget = 512 * mebibyte, least_budget = 64 * mebibyte;
constexpr std::uint64_t most_shared_budget = 128 * mebibyte;
constexpr std::uint32_t most_rows = 540, fewest_rows = 270;
constexpr int least_per_second = 60;

PictureRingSize of_rows(std::uint32_t rows, const PictureRingWish &wish, std::uint32_t pictures) {
    const double width = static_cast<double>(rows) * wish.window_width / wish.window_height;
    return {(static_cast<std::uint32_t>(std::lround(width)) + 1u) & ~1u, rows, pictures};
}
} // namespace

std::uint64_t picture_ring_budget(std::uint64_t gpu_memory_bytes, GpuKind kind) {
    const std::uint64_t most = kind == GpuKind::shared_memory ? most_shared_budget : most_budget;
    return gpu_memory_bytes == 0 ? most : std::clamp(gpu_memory_bytes / 16, least_budget, most);
}

PictureRingSize picture_ring_size(const PictureRingWish &wish) {
    if (!(wish.seconds > 0) || wish.window_width == 0 || wish.window_height == 0 || wish.most_pictures < 2)
        return {};
    const double asked = std::ceil(static_cast<double>(wish.seconds) * std::max(wish.pictures_per_second, least_per_second));
    const auto pictures = static_cast<std::uint32_t>(std::clamp(asked, 2.0, static_cast<double>(wish.most_pictures)));
    const std::uint32_t rows = std::min(most_rows, wish.window_height), least_rows = std::min(fewest_rows, rows);
    PictureRingSize size = of_rows(rows, wish, pictures);
    if (size.bytes() <= wish.most_bytes)
        return size;
    // Bytes go with the square of the rows.
    const double shrink = std::sqrt(static_cast<double>(wish.most_bytes) / static_cast<double>(size.bytes()));
    size = of_rows(std::max(static_cast<std::uint32_t>(rows * shrink), least_rows), wish, pictures);
    while (size.bytes() > wish.most_bytes && size.height > least_rows) // the width's rounding
        size = of_rows(size.height - 1, wish, pictures);
    size.pictures = pictures_within(pictures, size.bytes(), wish.most_bytes);
    return size;
}

std::uint32_t pictures_within(std::uint32_t pictures, std::uint64_t taken_bytes, std::uint64_t most_bytes) {
    if (taken_bytes <= most_bytes || pictures <= 2)
        return pictures;
    const std::uint64_t each = (taken_bytes + pictures - 1) / pictures;
    return static_cast<std::uint32_t>(std::max<std::uint64_t>(most_bytes / each, 2));
}

bool picture_ring_suits(int made_per_second, int now_per_second) {
    const std::int64_t made = std::max(made_per_second, least_per_second), now = std::max(now_per_second, least_per_second);
    return now * 3 <= made * 4 && made * 3 <= now * 4;
}
} // namespace kf
