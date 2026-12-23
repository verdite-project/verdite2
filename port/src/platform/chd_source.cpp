#include "chd_source.h"

#include <libchdr/chd.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <optional>
#include <string_view>
#include <vector>

namespace kf {
namespace {
constexpr std::size_t frame_bytes = disc_raw_bytes + 96;   // a sector and its subcode
constexpr std::size_t raw_data_offset = 24;                // MODE2 form 1
constexpr std::size_t largest_hunk = std::size_t{1} << 20; // chdman's own limit
constexpr u32 most_sectors = 450000;                       // past a 99-minute disc

struct FileCloser {
    void operator()(std::FILE *file) const { std::fclose(file); }
};
struct ChdCloser {
    void operator()(chd_file *chd) const { chd_close(chd); }
};
using File = std::unique_ptr<std::FILE, FileCloser>;
using Chd = std::unique_ptr<chd_file, ChdCloser>;

struct Track {
    bool raw = false; // whole sectors, not only their data
    u32 sectors = 0;
};

class ChdSource : public SectorSource {
public:
    ChdSource(File file, Chd chd, Track track)
        : file_(std::move(file)), chd_(std::move(chd)), track_(track), hunk_(chd_get_header(chd_.get())->hunkbytes) {}

    bool read_data(u32 lba, std::span<u8, disc_data_bytes> to) override {
        return read_frame(lba, track_.raw ? raw_data_offset : 0, to);
    }
    bool read_raw(u32 lba, std::span<u8, disc_raw_bytes> to) override { return track_.raw && read_frame(lba, 0, to); }
    [[nodiscard]] u32 sector_count() const override { return track_.sectors; }

private:
    bool read_frame(u32 lba, std::size_t offset, std::span<u8> to) {
        if (lba >= track_.sectors)
            return false;
        const std::size_t frames = hunk_.size() / frame_bytes;
        if (!load(static_cast<u32>(lba / frames)))
            return false;
        std::ranges::copy(std::span(hunk_).subspan(((lba % frames) * frame_bytes) + offset, to.size()), to.begin());
        return true;
    }

    // A hunk holds a few sectors, compressed as one; the last one read is kept.
    bool load(u32 number) {
        if (loaded_ == number)
            return true;
        loaded_.reset();
        if (chd_read(chd_.get(), number, hunk_.data()) != CHDERR_NONE)
            return false;
        loaded_ = number;
        return true;
    }

    File file_; // chd_ reads from it, so it is closed after
    Chd chd_;
    Track track_;
    std::vector<u8> hunk_;
    std::optional<u32> loaded_;
};

// The first track; nothing for one that is not data.
std::optional<Track> first_track(chd_file &chd) {
    std::array<char, 256> text{};
    u32 length = 0;
    for (const u32 tag : {CDROM_TRACK_METADATA2_TAG, CDROM_TRACK_METADATA_TAG}) {
        if (chd_get_metadata(&chd, tag, 0, text.data(), text.size() - 1, &length, nullptr, nullptr) != CHDERR_NONE)
            continue;
        const std::string_view track(text.data());
        const u32 sectors = static_cast<u32>(std::min<std::uint64_t>(chd_get_header(&chd)->unitcount, most_sectors));
        if (track.find(" TYPE:MODE2_RAW ") != std::string_view::npos)
            return Track{true, sectors};
        if (track.find(" TYPE:MODE1 ") != std::string_view::npos ||
            track.find(" TYPE:MODE2_FORM1 ") != std::string_view::npos)
            return Track{false, sectors};
    }
    return std::nullopt;
}

bool holds_a_cd(const chd_header &header) {
    return header.unitbytes == frame_bytes && header.hunkbytes >= frame_bytes && header.hunkbytes <= largest_hunk &&
           header.hunkbytes % frame_bytes == 0;
}

File open_file(const std::filesystem::path &path) {
#ifdef _WIN32
    return File(_wfopen(path.c_str(), L"rb"));
#else
    return File(std::fopen(path.c_str(), "rb"));
#endif
}
} // namespace

std::variant<std::unique_ptr<SectorSource>, std::string> open_chd(const std::filesystem::path &path) {
    File file = open_file(path);
    if (!file)
        return "Cannot open the disc image " + path.string() + ".";
    chd_file *opened = nullptr;
    const chd_error problem = chd_open_file(file.get(), CHD_OPEN_READ, nullptr, &opened);
    Chd chd(opened);
    if (problem == CHDERR_REQUIRES_PARENT)
        return path.string() + " holds only its differences from another .chd. Choose a whole one.";
    if (problem != CHDERR_NONE || !chd)
        return "Cannot read the disc image " + path.string() + ": " + chd_error_string(problem) + ".";
    const auto track = holds_a_cd(*chd_get_header(chd.get())) ? first_track(*chd) : std::nullopt;
    if (!track)
        return "This .chd is not of a data CD.";
    return std::make_unique<ChdSource>(std::move(file), std::move(chd), *track);
}
} // namespace kf
