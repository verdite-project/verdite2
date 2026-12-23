// Unit tests for the flash recorder's ring (port/src/renderer/picture_ring_size.h).
#include "picture_ring_size.h"

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

using namespace kf;

namespace {
constexpr std::uint64_t mebibyte = std::uint64_t{1} << 20;

PictureRingWish wish(int per_second, std::uint64_t most_bytes = 512 * mebibyte) {
    return {2, per_second, 1920, 1080, most_bytes, 2048};
}
} // namespace

TEST_CASE("two seconds at 60 are 120 pictures of 540 rows") {
    CHECK(picture_ring_size(wish(60)) == PictureRingSize{960, 540, 120});
    CHECK(picture_ring_size(wish(15)) == PictureRingSize{960, 540, 120}); // room for 60 at least
}

TEST_CASE("past the budget the pictures are smaller, then fewer") {
    const PictureRingSize smaller = picture_ring_size(wish(240));
    CHECK(smaller.pictures == 480);
    CHECK(smaller.height < 540);
    CHECK(smaller.height >= 270);
    CHECK(smaller.bytes() <= 512 * mebibyte);
    CHECK(smaller.bytes() > 500 * mebibyte);
    const PictureRingSize fewer = picture_ring_size(wish(1000, 64 * mebibyte));
    CHECK(fewer.height == 270);
    CHECK(fewer.pictures == 64 * mebibyte / (std::uint64_t{480} * 270 * 4));
}

TEST_CASE("a small window is kept at its own size, a GPU's layers are not exceeded") {
    PictureRingWish small = wish(60);
    small.window_width = 319, small.window_height = 200;
    CHECK(picture_ring_size(small) == PictureRingSize{320, 200, 120});
    PictureRingWish few_layers = wish(240);
    few_layers.most_pictures = 256;
    CHECK(picture_ring_size(few_layers).pictures == 256);
}

TEST_CASE("nothing to keep, or no window, is no ring") {
    PictureRingWish none = wish(60);
    none.seconds = 0;
    CHECK(picture_ring_size(none).pictures == 0);
    PictureRingWish minimised = wish(60);
    minimised.window_height = 0;
    CHECK(picture_ring_size(minimised).pictures == 0);
}

TEST_CASE("the budget is a sixteenth of the GPU's memory, within bounds") {
    CHECK(picture_ring_budget(4096 * mebibyte, GpuKind::own_memory) == 256 * mebibyte);
    CHECK(picture_ring_budget(24576 * mebibyte, GpuKind::own_memory) == 512 * mebibyte);
    CHECK(picture_ring_budget(256 * mebibyte, GpuKind::own_memory) == 64 * mebibyte);
    CHECK(picture_ring_budget(8192 * mebibyte, GpuKind::shared_memory) == 128 * mebibyte);
    CHECK(picture_ring_budget(0, GpuKind::own_memory) == 512 * mebibyte);
}

TEST_CASE("the driver's own padding counts") {
    CHECK(pictures_within(100, 150, 100) == 50); // two bytes each, rounded up
    CHECK(pictures_within(100, 100, 100) == 100);
    CHECK(pictures_within(4, 1000, 1) == 2);
}

TEST_CASE("a ring suits a rate until it moves by more than a third") {
    CHECK(picture_ring_suits(60, 80));
    CHECK_FALSE(picture_ring_suits(60, 81));
    CHECK_FALSE(picture_ring_suits(240, 144));
    CHECK(picture_ring_suits(15, 60)); // both have room for 60
}
