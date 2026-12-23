// Unit tests for reading a disc image (port/include/kf/platform/disc_image.h),
// whole ones and broken ones, made here.
#include <kf/platform/disc_image.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

namespace {
using namespace kf;
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

class TemporaryFolder {
public:
    TemporaryFolder()
        : path_(std::filesystem::temp_directory_path() / ("kf_disc_image_test." + std::to_string(getpid()))) {
        std::filesystem::create_directories(path_);
    }
    ~TemporaryFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(path_, ignored);
    }
    TemporaryFolder(const TemporaryFolder &) = delete;
    TemporaryFolder &operator=(const TemporaryFolder &) = delete;

    [[nodiscard]] std::filesystem::path write(const char *name, std::span<const u8> bytes) const {
        std::ofstream file(path_ / name, std::ios::binary);
        file.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        return path_ / name;
    }
    [[nodiscard]] std::filesystem::path write(const char *name, std::string_view text) const {
        return write(name, std::span(reinterpret_cast<const u8 *>(text.data()), text.size()));
    }

private:
    std::filesystem::path path_;
};

using Sectors = std::vector<u8>; // disc_data_bytes each
constexpr u32 root_lba = 18, folder_lba = 19, file_lba = 20;
constexpr u32 file_bytes = 3000;

std::size_t at_sector(u32 lba) { return std::size_t{lba} * disc_data_bytes; }

void put_long(Sectors &image, std::size_t at, u32 value) {
    for (std::size_t i = 0; i < 4; ++i)
        image[at + i] = static_cast<u8>(value >> (8 * i));
}

struct Entry {
    std::string_view name;
    DiscFile file;
    bool is_directory = false;
};
// The bytes written.
std::size_t put_record(Sectors &image, std::size_t at, const Entry &entry) {
    const std::size_t length = 33 + entry.name.size() + ((entry.name.size() + 1) % 2);
    image[at] = static_cast<u8>(length);
    put_long(image, at + 2, entry.file.lba);
    put_long(image, at + 10, entry.file.bytes);
    image[at + 25] = entry.is_directory ? 2 : 0;
    image[at + 32] = static_cast<u8>(entry.name.size());
    std::ranges::copy(entry.name, image.begin() + static_cast<std::ptrdiff_t>(at + 33));
    return length;
}

// A volume with \GAME.EXE;1 and \CD\TALK.T;1, one file of 3,000 counted bytes.
Sectors small_volume() {
    Sectors image(at_sector(file_lba + 2));
    const std::size_t descriptor = at_sector(16);
    std::ranges::copy(std::string_view("\1CD001"), image.begin() + static_cast<std::ptrdiff_t>(descriptor));
    std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(descriptor + 40), 32, u8{' '});
    std::ranges::copy(std::string_view("SLUS-00158"), image.begin() + static_cast<std::ptrdiff_t>(descriptor + 40));
    put_record(image, descriptor + 156, {{"\0", 1}, {root_lba, disc_data_bytes}, true});
    std::size_t at = at_sector(root_lba);
    at += put_record(image, at, {"CD", {folder_lba, disc_data_bytes}, true});
    put_record(image, at, {"GAME.EXE;1", {file_lba, file_bytes}});
    put_record(image, at_sector(folder_lba), {"TALK.T;1", {file_lba, file_bytes}});
    for (std::size_t i = 0; i < file_bytes; ++i)
        image[at_sector(file_lba) + i] = static_cast<u8>(i * 7);
    return image;
}

std::vector<u8> as_raw(const Sectors &image) {
    std::vector<u8> raw(image.size() / disc_data_bytes * disc_raw_bytes);
    for (std::size_t i = 0; i * disc_data_bytes < image.size(); ++i) {
        const auto sector = raw.begin() + static_cast<std::ptrdiff_t>(i * disc_raw_bytes);
        std::fill_n(sector + 1, 10, u8{0xFF});
        std::copy_n(image.begin() + static_cast<std::ptrdiff_t>(i * disc_data_bytes), disc_data_bytes, sector + 24);
    }
    return raw;
}

std::optional<DiscImage> opened(const std::filesystem::path &path) {
    auto disc = DiscImage::open(path);
    if (auto *image = std::get_if<DiscImage>(&disc))
        return std::move(*image);
    return std::nullopt;
}

void expect_small_volume(const DiscImage &disc) {
    expect(disc.volume_id() == "SLUS-00158", "the volume's name without its padding");
    const auto file = disc.find("cdrom:\\CD\\TALK.T;1");
    expect(file && file->lba == file_lba && file->bytes == file_bytes && file->sectors() == 2, "a file in a folder");
    expect(disc.find("cd/talk.t").has_value(), "in any case, without the version");
    expect(!disc.find("CD") && !disc.find("GAME.EXE;1/TALK.T") && !disc.find("CD/NONE.T") && !disc.find(""),
           "a folder is no file, a file no folder, and what is not there is not found");
    const std::vector<u8> bytes = disc.read_file("GAME.EXE");
    expect(bytes.size() == file_bytes && bytes[2999] == static_cast<u8>(2999 * 7), "a whole file, to its last byte");
}

void test_formats(const TemporaryFolder &folder) {
    const Sectors image = small_volume();
    const auto iso = opened(folder.write("disc.iso", image));
    expect(iso.has_value(), "an .iso opens");
    std::array<u8, disc_raw_bytes> raw_sector{};
    if (iso) {
        expect_small_volume(*iso);
        expect(!iso->read_raw(16, raw_sector), "an .iso has no raw sectors");
    }
    (void)folder.write("disc.bin", as_raw(image));
    const auto cue = opened(folder.write("disc.CUE", "FILE \"disc.bin\" BINARY\r\n  TRACK 01 MODE2/2352\r\n"));
    expect(cue.has_value(), "a .cue opens its .bin");
    if (cue) {
        expect_small_volume(*cue);
        expect(cue->read_raw(16, raw_sector) && raw_sector[25] == 'C', "a raw sector");
        std::array<u8, disc_data_bytes> data{};
        expect(!cue->read_data(file_lba + 2, data) && !cue->read_data(0xFFFFFFFF, data), "past the image's end");
        expect(cue->read_data(16, data) && data[1] == 'C', "a good read after a failed one");
    }
}

void put_big(std::vector<u8> &bytes, std::size_t at, std::uint64_t value, std::size_t length) {
    for (std::size_t i = 0; i < length; ++i)
        bytes[at + i] = static_cast<u8>(value >> (8 * (length - 1 - i)));
}

// A .chd as chdman lays an uncompressed one out: the header, the track's description, where each hunk is, the hunks.
constexpr std::size_t chd_frame_bytes = disc_raw_bytes + 96, chd_hunk_frames = 8;
constexpr std::size_t chd_hunk_bytes = chd_frame_bytes * chd_hunk_frames;
constexpr std::size_t chd_header_bytes = 124, chd_track_at = chd_header_bytes, chd_map_at = 1024;
std::vector<u8> as_chd(const Sectors &image, std::string_view track) {
    const std::vector<u8> raw = as_raw(image);
    const std::size_t frames = raw.size() / disc_raw_bytes;
    const std::size_t hunks = (frames + chd_hunk_frames - 1) / chd_hunk_frames;
    std::vector<u8> chd((hunks + 1) * chd_hunk_bytes);
    std::ranges::copy(std::string_view("MComprHD"), chd.begin());
    put_big(chd, 8, chd_header_bytes, 4);
    put_big(chd, 12, 5, 4); // the version; the four compressors stay 0, none
    put_big(chd, 32, frames * chd_frame_bytes, 8);
    put_big(chd, 40, chd_map_at, 8);
    put_big(chd, 48, chd_track_at, 8);
    put_big(chd, 56, chd_hunk_bytes, 4);
    put_big(chd, 60, chd_frame_bytes, 4);
    std::ranges::copy(std::string_view("CHT2"), chd.begin() + chd_track_at);
    put_big(chd, chd_track_at + 5, track.size() + 1, 3);
    std::ranges::copy(track, chd.begin() + chd_track_at + 16);
    for (std::size_t hunk = 0; hunk < hunks; ++hunk)
        put_big(chd, chd_map_at + (4 * hunk), hunk + 1, 4);
    for (std::size_t frame = 0; frame < frames; ++frame)
        std::copy_n(raw.begin() + static_cast<std::ptrdiff_t>(frame * disc_raw_bytes), disc_raw_bytes,
                    chd.begin() + static_cast<std::ptrdiff_t>(chd_hunk_bytes + (frame * chd_frame_bytes)));
    return chd;
}

void test_chd(const TemporaryFolder &folder) {
    constexpr std::string_view track =
        "TRACK:1 TYPE:MODE2_RAW SUBTYPE:NONE FRAMES:22 PREGAP:0 PGTYPE:MODE1 PGSUB:NONE POSTGAP:0";
    const std::vector<u8> whole = as_chd(small_volume(), track);
    const auto disc = opened(folder.write("disc.chd", whole));
    expect(disc.has_value(), "a .chd opens");
    if (disc) {
        expect_small_volume(*disc);
        std::array<u8, disc_raw_bytes> raw_sector{};
        expect(disc->sector_count() == file_lba + 2, "its sectors");
        expect(disc->read_raw(16, raw_sector) && raw_sector[25] == 'C', "its raw sectors");
        expect(!disc->read_raw(file_lba + 2, raw_sector) && !disc->read_raw(0xFFFFFFFF, raw_sector), "past its end");
    }
    const auto is_opened = [&](std::span<const u8> bytes) {
        return opened(folder.write("bad.chd", bytes)).has_value();
    };
    expect(!is_opened(as_chd(small_volume(), "TRACK:1 TYPE:AUDIO SUBTYPE:NONE FRAMES:22 PREGAP:0 PGTYPE:MODE2_RAW ")),
           "a music disc");
    for (const std::size_t length : {std::size_t{0}, std::size_t{7}, chd_header_bytes, chd_map_at + 2, chd_hunk_bytes})
        expect(!is_opened(std::span(whole).first(length)), "one cut short");
    // Every byte of the header, the track and the map set to ones in turn: refused or read, never a crash.
    for (std::size_t at = 0; at < chd_map_at + 12; ++at) {
        std::vector<u8> broken = whole;
        broken[at] = 0xFF;
        if (const auto odd = opened(folder.write("broken.chd", broken)))
            (void)odd->read_file("GAME.EXE");
    }
}

void test_refused(const TemporaryFolder &folder) {
    expect(!opened(folder.write("none.iso", std::string_view(""))), "an empty file");
    expect(!opened(folder.write("text.iso", std::string(40000, 'x'))), "a file with no volume");
    expect(!opened("/no/such/folder/disc.cue"), "a file that is not there");
    for (const char *sheet : {"", "FILE \"", "FILE \"\" BINARY", "FILE \"../disc.bin\" BINARY",
                              "FILE \"/etc/passwd\" BINARY", "FILE \"missing.bin\" BINARY"})
        expect(!opened(folder.write("bad.cue", std::string_view(sheet))), "a sheet without a file beside it");
}

void test_broken_directories(const TemporaryFolder &folder) {
    const auto with = [&folder](auto change) {
        Sectors image = small_volume();
        change(image);
        return opened(folder.write("broken.iso", image));
    };
    const std::size_t root = at_sector(root_lba);
    auto disc = with([&](Sectors &image) { image[root + 32] = 200; });
    expect(disc && !disc->find("GAME.EXE"), "a name past its record");
    disc = with([&](Sectors &image) { image[root] = 5; });
    expect(disc && !disc->find("GAME.EXE"), "a record shorter than its header");
    disc = with([&](Sectors &image) {
        std::fill_n(image.begin() + static_cast<std::ptrdiff_t>(root), disc_data_bytes, u8{0xFF});
    });
    expect(disc && !disc->find("GAME.EXE"), "records of nothing but ones");
    disc = with([&](Sectors &image) { put_long(image, at_sector(16) + 156 + 10, 0xFFFFFFFF); });
    expect(disc && disc->find("GAME.EXE") && !disc->find("NONE"), "a folder with an absurd size");
    const std::size_t file_record = root + 36;
    disc = with([&](Sectors &image) { put_long(image, file_record + 10, 0xFFFFFFFF); });
    expect(disc && disc->read_file("GAME.EXE").empty(), "a file larger than any disc");
    disc = with([&](Sectors &image) { put_long(image, file_record + 10, 40000); });
    expect(disc && disc->read_file("GAME.EXE").empty(), "a file past the image's end");
}
} // namespace

int main() {
    const TemporaryFolder folder;
    test_formats(folder);
    test_chd(folder);
    test_refused(folder);
    test_broken_directories(folder);
    if (failures == 0)
        std::puts("disc image: ok");
    return failures == 0 ? 0 : 1;
}
