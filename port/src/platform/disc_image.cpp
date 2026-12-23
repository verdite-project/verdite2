#include <kf/platform/disc_image.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <system_error>

namespace kf {
namespace {
constexpr std::size_t raw_data_offset = 24; // MODE2 form 1
constexpr u32 volume_descriptor_lba = 16;
constexpr u32 most_sectors = 450000; // past a 99-minute disc
constexpr std::array<u8, 12> sync_pattern = {0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0};

// A .bin of raw sectors, or an .iso of their data.
class FileSource : public SectorSource {
public:
    FileSource(std::ifstream file, bool raw, u32 sectors) : file_(std::move(file)), raw_(raw), sectors_(sectors) {}

    bool read_data(u32 lba, std::span<u8, disc_data_bytes> to) override {
        if (lba >= sectors_)
            return false;
        return raw_ ? read_at((std::uint64_t{lba} * disc_raw_bytes) + raw_data_offset, to)
                    : read_at(std::uint64_t{lba} * disc_data_bytes, to);
    }
    bool read_raw(u32 lba, std::span<u8, disc_raw_bytes> to) override {
        return raw_ && lba < sectors_ && read_at(std::uint64_t{lba} * disc_raw_bytes, to);
    }
    [[nodiscard]] u32 sector_count() const override { return sectors_; }

private:
    bool read_at(std::uint64_t offset, std::span<u8> to) {
        file_.clear();
        file_.seekg(static_cast<std::streamoff>(offset));
        return static_cast<bool>(
            file_.read(reinterpret_cast<char *>(to.data()), static_cast<std::streamsize>(to.size())));
    }

    std::ifstream file_;
    bool raw_;
    u32 sectors_;
};

bool same_letters(std::string_view a, std::string_view b) {
    return std::ranges::equal(a, b, [](char x, char y) {
        return std::toupper(static_cast<unsigned char>(x)) == std::toupper(static_cast<unsigned char>(y));
    });
}

bool has_extension(const std::filesystem::path &path, std::string_view extension) {
    return same_letters(path.extension().string(), extension);
}

// The track's file, which must be beside its sheet; empty when there is none.
std::filesystem::path bin_of_cue(const std::filesystem::path &cue) {
    constexpr std::size_t longest_sheet = 65536;
    std::ifstream file(cue, std::ios::binary);
    std::string text(longest_sheet, '\0');
    file.read(text.data(), static_cast<std::streamsize>(text.size()));
    text.resize(static_cast<std::size_t>(file.gcount()));
    constexpr std::string_view opening = "FILE \"";
    const std::size_t at = text.find(opening);
    if (at == std::string::npos)
        return {};
    const std::size_t start = at + opening.size(), end = text.find('"', start);
    if (end == std::string::npos)
        return {};
    const std::string name = text.substr(start, end - start);
    if (name.empty() || name.find_first_of("/\\") != std::string::npos)
        return {};
    return cue.parent_path() / name;
}

using Source = std::variant<std::unique_ptr<SectorSource>, std::string>;

Source open_file(const std::filesystem::path &path) {
    std::ifstream file(path, std::ios::binary);
    std::array<u8, sync_pattern.size()> head{};
    if (!file.read(reinterpret_cast<char *>(head.data()), head.size()))
        return "Cannot open the disc image " + path.string() + ".";
    std::error_code problem;
    const std::uintmax_t bytes = std::filesystem::file_size(path, problem);
    if (problem)
        return "Cannot open the disc image " + path.string() + ".";
    const bool raw = head == sync_pattern;
    const std::uintmax_t sectors = bytes / (raw ? disc_raw_bytes : disc_data_bytes);
    return std::make_unique<FileSource>(std::move(file), raw,
                                        static_cast<u32>(std::min<std::uintmax_t>(sectors, most_sectors)));
}

Source open_source(const std::filesystem::path &path) {
    if (has_extension(path, ".chd"))
        return "This build does not read .chd images yet. Choose the disc's .cue, .bin or .iso.";
    if (!has_extension(path, ".cue"))
        return open_file(path);
    const std::filesystem::path bin = bin_of_cue(path);
    if (bin.empty())
        return "Cannot read the CUE sheet " + path.string() + ", or it names no .bin beside it.";
    return open_file(bin);
}

u32 long_at(std::span<const u8> bytes, std::size_t at) {
    return bytes[at] | (u32{bytes[at + 1]} << 8) | (u32{bytes[at + 2]} << 16) | (u32{bytes[at + 3]} << 24);
}

// One name of a directory: where it is, and whether it is a directory.
struct Record {
    DiscFile file;
    bool is_directory = false;
    std::string_view name;
};
constexpr std::size_t record_header_bytes = 33;
// The record at the front of bytes; nothing at the end of a sector's records.
std::optional<Record> next_record(std::span<const u8> bytes) {
    if (bytes.empty() || bytes[0] <= record_header_bytes || bytes[0] > bytes.size())
        return std::nullopt;
    const std::size_t name_bytes = bytes[32];
    if (record_header_bytes + name_bytes > bytes[0])
        return std::nullopt;
    return Record{{long_at(bytes, 2), long_at(bytes, 10)},
                  (bytes[25] & 2) != 0,
                  {reinterpret_cast<const char *>(bytes.data() + record_header_bytes), name_bytes}};
}

std::optional<Record> find_in_directory(const DiscImage &disc, const DiscFile &directory, std::string_view name) {
    constexpr u32 longest_directory = 64; // far past any real one, and a stop for a broken size
    std::array<u8, disc_data_bytes> sector{};
    for (u32 i = 0; i < std::min(directory.sectors(), longest_directory); ++i) {
        if (!disc.read_data(directory.lba + i, sector))
            return std::nullopt;
        std::span<const u8> left(sector);
        while (const auto record = next_record(left)) {
            if (same_letters(record->name, name))
                return Record{record->file, record->is_directory, {}};
            left = left.subspan(left[0]);
        }
    }
    return std::nullopt;
}

std::vector<std::string> path_parts(std::string_view path) {
    constexpr std::string_view device = "cdrom:";
    if (path.size() >= device.size() && same_letters(path.substr(0, device.size()), device))
        path.remove_prefix(device.size());
    std::vector<std::string> parts;
    while (!path.empty()) {
        const std::size_t end = std::min(path.find_first_of("/\\"), path.size());
        if (end > 0)
            parts.emplace_back(path.substr(0, end));
        path.remove_prefix(std::min(end + 1, path.size()));
    }
    if (!parts.empty() && parts.back().find(';') == std::string::npos)
        parts.back() += ";1";
    return parts;
}
} // namespace

std::variant<DiscImage, std::string> DiscImage::open(const std::filesystem::path &path) {
    Source opened = open_source(path);
    if (auto *problem = std::get_if<std::string>(&opened))
        return std::move(*problem);
    auto source = std::move(std::get<std::unique_ptr<SectorSource>>(opened));
    std::array<u8, disc_data_bytes> descriptor{};
    constexpr std::array<u8, 6> primary_volume = {1, 'C', 'D', '0', '0', '1'};
    if (!source->read_data(volume_descriptor_lba, descriptor) ||
        !std::ranges::equal(std::span(descriptor).first(primary_volume.size()), primary_volume))
        return "This is not a disc image, or not of a data disc.";
    constexpr std::size_t id_at = 40, id_bytes = 32, root_at = 156;
    std::string id(reinterpret_cast<const char *>(descriptor.data() + id_at), id_bytes);
    id.erase(id.find_last_not_of(" \0", std::string::npos, 2) + 1);
    return DiscImage(std::move(source), std::move(id),
                     {long_at(descriptor, root_at + 2), long_at(descriptor, root_at + 10)});
}

std::optional<DiscFile> DiscImage::find(std::string_view path) const {
    const std::vector<std::string> parts = path_parts(path);
    if (parts.empty())
        return std::nullopt;
    DiscFile at = root_;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const auto record = find_in_directory(*this, at, parts[i]);
        if (!record || record->is_directory != (i + 1 < parts.size()))
            return std::nullopt;
        at = record->file;
    }
    return at;
}

std::vector<u8> DiscImage::read_file(std::string_view path) const {
    constexpr u32 largest = 64 * 1024 * 1024; // no file read whole is near it
    const auto file = find(path);
    if (!file || file->bytes > largest)
        return {};
    std::vector<u8> bytes(std::size_t{file->sectors()} * disc_data_bytes);
    for (u32 i = 0; i < file->sectors(); ++i)
        if (!read_data(file->lba + i,
                       std::span(bytes).subspan(i * disc_data_bytes).first<disc_data_bytes>()))
            return {};
    bytes.resize(file->bytes);
    return bytes;
}
} // namespace kf
