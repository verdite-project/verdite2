// Unit tests for the icon off the disc (port/include/kf/platform/card_icon.h) and the desktop entry
// (window_icon.h). The disc is made here, with a picture of its own.
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <kf/platform/card_icon.h>
#include <kf/platform/window_icon.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>

using namespace kf;
namespace fs = std::filesystem;

namespace {
constexpr u32 archive_lba = 30, program_lba = 1000, sectors = 1200;
constexpr std::size_t usual_place = 0x14D210, program_place = 0x56DB4;

// Colour 1 is red, 2 green, 3 blue.
std::array<u8, CardIcon::palette_bytes> palette() { return {0xFF, 0x7F, 0x1F, 0x00, 0xE0, 0x03, 0x00, 0x7C}; }

// The first frame is all red but for its first two pixels, background and green; the others are all blue.
std::array<u8, CardIcon::pixel_bytes> pixels() {
    std::array<u8, CardIcon::pixel_bytes> made{};
    for (std::size_t at = 0; at < made.size(); ++at)
        made[at] = at % (CardIcon::frame_count * CardIcon::row_bytes) < CardIcon::row_bytes ? 0x11 : 0x33;
    made[0] = 0x20;
    return made;
}

using Pixel = std::array<u8, 4>;
Pixel pixel_at(const std::vector<u8> &picture, std::size_t side, std::size_t x, std::size_t y) {
    Pixel pixel{};
    std::copy_n(picture.begin() + static_cast<std::ptrdiff_t>((y * side + x) * 4), 4, pixel.begin());
    return pixel;
}
constexpr Pixel red{255, 0, 0, 255}, green{0, 255, 0, 255}, blue{0, 0, 255, 255};

std::size_t number_at(const std::vector<u8> &file, std::size_t at, std::size_t bytes) {
    std::size_t value = 0;
    for (std::size_t i = 0; i < bytes; ++i)
        value |= std::size_t{file.at(at + i)} << (8 * i);
    return value;
}

class Image {
public:
    Image() : bytes_(std::size_t{sectors} * disc_data_bytes, '\0') {
        bytes_.replace(16 * disc_data_bytes, 6, "\1CD001");
        put_record(16 * disc_data_bytes + 156, "", 20, disc_data_bytes, true);
        std::size_t at = 20 * disc_data_bytes;
        at = put_record(at, "CD", 21, disc_data_bytes, true);
        put_record(at, "GAME.EXE;1", program_lba, 0x60000, false);
        put_record(21 * disc_data_bytes, "COM", 22, disc_data_bytes, true);
        put_record(22 * disc_data_bytes, "FDAT.T;1", archive_lba, 0x180000, false);
    }
    void put(std::size_t at, std::span<const u8> what) {
        std::ranges::copy(what, bytes_.begin() + static_cast<std::ptrdiff_t>(at));
    }
    void put_icon(std::size_t in_archive) {
        const std::size_t at = std::size_t{archive_lba} * disc_data_bytes + in_archive;
        put(at, palette());
        put(at + 0x30, pixels());
    }
    void put_program_palette() {
        std::array<u8, CardIcon::palette_bytes> blank_first = palette();
        blank_first[0] = blank_first[1] = 0;
        put(std::size_t{program_lba} * disc_data_bytes + program_place, blank_first);
    }
    std::optional<CardIcon> icon(int frame = 0) const {
        const fs::path path =
            fs::temp_directory_path() / ("kf2-icon-" + std::to_string(std::random_device{}()) + ".iso");
        std::ofstream(path, std::ios::binary) << bytes_;
        const auto opened = DiscImage::open(path);
        const auto *disc = std::get_if<DiscImage>(&opened);
        REQUIRE(disc);
        const auto found = card_icon_on(*disc, frame);
        std::error_code error;
        fs::remove(path, error);
        return found;
    }

private:
    std::size_t put_record(std::size_t at, const std::string &name, u32 lba, u32 size, bool folder) {
        const std::size_t length = (33 + std::max<std::size_t>(name.size(), 1) + 1) & ~std::size_t{1};
        const auto put_le32 = [this](std::size_t to, u32 value) {
            for (std::size_t i = 0; i < 4; ++i)
                bytes_[to + i] = static_cast<char>(value >> (8 * i));
        };
        bytes_[at] = static_cast<char>(length);
        put_le32(at + 2, lba);
        put_le32(at + 10, size);
        bytes_[at + 25] = folder ? 2 : 0;
        bytes_[at + 32] = static_cast<char>(std::max<std::size_t>(name.size(), 1));
        std::ranges::copy(name, bytes_.begin() + static_cast<std::ptrdiff_t>(at + 33));
        return at + length;
    }
    std::string bytes_;
};

void check_the_first_frame(const std::optional<CardIcon> &icon) {
    REQUIRE(icon.has_value());
    const std::vector<u8> small = icon ? icon->enlarged(1) : std::vector<u8>{};
    REQUIRE(small.size() == 16 * 16 * 4);
    CHECK(pixel_at(small, 16, 0, 0)[3] == 0);
    CHECK(pixel_at(small, 16, 1, 0) == green);
    CHECK(pixel_at(small, 16, 2, 0) == red);
    CHECK(pixel_at(small, 16, 15, 15) == red);
}
} // namespace

TEST_CASE("a frame's pixels, the background clear, in whole multiples") {
    const CardIcon icon(palette(), pixels(), 0);
    const std::vector<u8> large = icon.enlarged(3);
    REQUIRE(large.size() == 48 * 48 * 4);
    CHECK(pixel_at(large, 48, 2, 2)[3] == 0);
    CHECK(pixel_at(large, 48, 3, 0) == green);
    CHECK(pixel_at(large, 48, 5, 2) == green);
    CHECK(pixel_at(large, 48, 6, 2) == red);
    CHECK(pixel_at(CardIcon(palette(), pixels(), 2).enlarged(1), 16, 0, 0) == blue);
}

TEST_CASE("the icon is found where the disc has it, or wherever it was moved to") {
    Image usual;
    usual.put_program_palette();
    usual.put_icon(usual_place);
    check_the_first_frame(usual.icon());
    Image moved;
    moved.put_program_palette();
    moved.put_icon(0x1234);
    check_the_first_frame(moved.icon());
}

TEST_CASE("no icon on the disc is no icon") {
    Image without;
    without.put_program_palette();
    CHECK_FALSE(without.icon());
    Image cut_off; // the palette at the archive's very end
    cut_off.put_program_palette();
    cut_off.put(std::size_t{archive_lba} * disc_data_bytes + 0x180000 - 40, palette());
    CHECK_FALSE(cut_off.icon());
}

TEST_CASE("a desktop entry for any path") {
    CHECK(desktop_entry_text("/home/me/Verdite2.AppImage").find("\nExec=\"/home/me/Verdite2.AppImage\" %f\n") !=
          std::string::npos);
    CHECK(desktop_entry_text("/a b/50%/$x\"y\\z\nExec=evil")
              .find("\nExec=\"/a b/50%%/\\\\$x\\\\\"y\\\\\\\\zExec=evil\" %f\n") != std::string::npos);
}

TEST_CASE("the Windows icon file") {
    const std::vector<u8> file = windows_icon_file(CardIcon(palette(), pixels(), 0));
    CHECK(number_at(file, 0, 2) == 0);
    CHECK(number_at(file, 2, 2) == 1);
    REQUIRE(number_at(file, 4, 2) == 4);
    std::size_t end = 6 + 4 * 16;
    for (std::size_t entry = 0; entry < 4; ++entry) {
        const std::size_t side = std::array<std::size_t, 4>{16, 32, 48, 256}.at(entry), at = 6 + entry * 16;
        CAPTURE(side);
        CHECK(number_at(file, at, 1) == side % 256);
        CHECK(number_at(file, at + 1, 1) == side % 256);
        CHECK(number_at(file, at + 6, 2) == 32);
        const std::size_t picture = number_at(file, at + 12, 4);
        CHECK(picture == end); // no gap, no overlap
        end = picture + number_at(file, at + 8, 4);
        REQUIRE(end <= file.size());
        CHECK(number_at(file, picture, 4) == 40);
        CHECK(number_at(file, picture + 4, 4) == side);
        CHECK(number_at(file, picture + 8, 4) == side * 2);
        // The bottom row is first, blue before red; the top left corner is clear and green next to it.
        CHECK(number_at(file, picture + 40, 4) == 0xFFFF0000);
        const std::size_t top = picture + 40 + (side - 1) * side * 4;
        CHECK(number_at(file, top + 3, 1) == 0);
        CHECK(number_at(file, top + side / 16 * 4, 4) == 0xFF00FF00);
    }
    CHECK(end == file.size());
}
