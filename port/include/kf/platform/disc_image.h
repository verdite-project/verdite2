#ifndef KF_PLATFORM_DISC_IMAGE_H
#define KF_PLATFORM_DISC_IMAGE_H

// A disc image the player supplies, read by sector and by file: a .cue with its
// .bin, a .bin, an .iso, or a .chd. What is in it is untrusted: a read past its end or a
// broken directory is a failed read, never a crash.

#include <kf/platform/types.h>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace kf {
inline constexpr std::size_t disc_data_bytes = 2048; // of a sector
inline constexpr std::size_t disc_raw_bytes = 2352;  // sync, header, subheader, data

// Where an image's bytes come from.
class SectorSource {
public:
    virtual ~SectorSource() = default;
    [[nodiscard]] virtual bool read_data(u32 lba, std::span<u8, disc_data_bytes> to) = 0;
    // False too when the image keeps only the data.
    [[nodiscard]] virtual bool read_raw(u32 lba, std::span<u8, disc_raw_bytes> to) = 0;
    [[nodiscard]] virtual u32 sector_count() const = 0;
};

struct DiscFile {
    u32 lba = 0;
    u32 bytes = 0;
    [[nodiscard]] u32 sectors() const { return static_cast<u32>((bytes + (disc_data_bytes - 1)) / disc_data_bytes); }
};

class DiscImage {
public:
    // The image, or why it cannot be read, as a sentence for the player.
    [[nodiscard]] static std::variant<DiscImage, std::string> open(const std::filesystem::path &path);

    [[nodiscard]] bool read_data(u32 lba, std::span<u8, disc_data_bytes> to) const {
        return source_->read_data(lba, to);
    }
    [[nodiscard]] bool read_raw(u32 lba, std::span<u8, disc_raw_bytes> to) const { return source_->read_raw(lba, to); }

    [[nodiscard]] u32 sector_count() const { return source_->sector_count(); }

    // An ISO9660 path: "\\OP\\OP.D;1", "CD/COM/TALK.T", with or without "cdrom:"
    // and the version, in any case.
    [[nodiscard]] std::optional<DiscFile> find(std::string_view path) const;
    // A whole file; empty when it is not there or cannot be read.
    [[nodiscard]] std::vector<u8> read_file(std::string_view path) const;
    [[nodiscard]] const std::string &volume_id() const { return volume_id_; } // "SLUS-00158"

private:
    DiscImage(std::unique_ptr<SectorSource> source, std::string volume_id, DiscFile root)
        : source_(std::move(source)), volume_id_(std::move(volume_id)), root_(root) {}

    std::unique_ptr<SectorSource> source_;
    std::string volume_id_;
    DiscFile root_;
};
} // namespace kf

#endif // KF_PLATFORM_DISC_IMAGE_H
