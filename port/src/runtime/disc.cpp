#include "runtime.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

// Read-only access to the user's original disc image: a single-track MODE2/2352
// BIN (optionally through its CUE sheet) or a 2048-byte ISO image.

namespace kf::psx {
namespace {
namespace fs = std::filesystem;
constexpr u32 sector_bytes = 2048;
constexpr u32 raw_sector_bytes = 2352;
constexpr u32 raw_mode2_data_offset = 24;
constexpr u32 volume_descriptor_lba = 16;
constexpr u32 directory_record_bytes = 33; // before the name
constexpr std::size_t maximum_cue_bytes = 65536;
constexpr u32 maximum_sectors = 450000; // past a 99-minute disc
constexpr std::array<u8, 12> sync_pattern = {0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0};

struct FileCloser {
    void operator()(std::FILE *file) const { std::fclose(file); }
};
using File = std::unique_ptr<std::FILE, FileCloser>;

struct Disc {
    File file;
    u32 stride, data_offset;
    u32 sector_count;
    u32 root_lba, root_size;
};
Disc disc;

// The files the port reads. A dump cut short still opens, and would fail hours in.
constexpr std::array needed_files = {
    "CD\\COM\\FDAT.T", "CD\\COM\\ITEM.T", "CD\\COM\\MO.T",  "CD\\COM\\RTIM.T", "CD\\COM\\RTMD.T",
    "CD\\COM\\TALK.T", "CD\\COM\\VAB.T",  "OP\\OP.D",         "OP\\OP0.S",        "OP\\OP1.S",
    "OP\\OP2.S",        "OP\\ED0.S",        "OP\\ED1.S"};

constexpr std::string_view wanted_serial = "SLUS-00158";
constexpr const char *japanese_disc =
    "This is the Japanese King's Field II. The port needs the US disc, SLUS-00158 (King's Field).";
struct OtherDisc {
    std::string_view serial;
    const char *message;
};
// The series was renumbered for the West, so these are the likely mistakes.
constexpr std::array<OtherDisc, 3> other_discs = {{
    {"SLUS-00255", "This is King's Field II (SLUS-00255), which is a different game. The series was renumbered for the "
                   "West: this port is of King's Field (SLUS-00158), the US release of the Japanese King's Field II."},
    {"SLPS-00069", japanese_disc},
    {"SLPS-91003", japanese_disc},
}};

u32 le32(const u8 *bytes) {
    return bytes[0] | (bytes[1] << 8) | (bytes[2] << 16) | (u32(bytes[3]) << 24);
}

bool has_extension(const fs::path &path, std::string_view wanted) {
    std::string extension = path.extension().string();
    std::ranges::transform(extension, extension.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return extension == wanted;
}

// The .bin a CUE sheet names first, beside it; empty when it names none there.
fs::path bin_from_cue(const fs::path &path) {
    const File cue(std::fopen(path.string().c_str(), "rb"));
    if (!cue)
        return {};
    std::string text(maximum_cue_bytes, '\0');
    text.resize(std::fread(text.data(), 1, text.size(), cue.get()));
    const auto file = text.find("FILE \"");
    if (file == std::string::npos)
        return {};
    const auto end = text.find('"', file + 6);
    if (end == std::string::npos)
        return {};
    const auto name = text.substr(file + 6, end - file - 6);
    if (name.empty() || name.find_first_of("/\\") != std::string::npos)
        return {};
    return path.parent_path() / name;
}

bool upper_equal(const std::string &a, const char *b, std::size_t length) {
    if (a.size() != length)
        return false;
    for (std::size_t i = 0; i < length; ++i)
        if (std::toupper(static_cast<unsigned char>(a[i])) != std::toupper(static_cast<unsigned char>(b[i])))
            return false;
    return true;
}
}

namespace {
std::optional<std::string> open_image(const fs::path &path) {
    if (has_extension(path, ".chd"))
        return "This build does not read .chd images yet. Choose the disc's .cue, .bin or .iso.";
    const fs::path image = has_extension(path, ".cue") ? bin_from_cue(path) : path;
    if (image.empty())
        return "Cannot read the CUE sheet " + path.string() + ", or it names no .bin beside it.";
    std::error_code error;
    const std::uintmax_t size = fs::file_size(image, error);
    disc.file.reset(error ? nullptr : std::fopen(image.string().c_str(), "rb"));
    if (!disc.file)
        return "Cannot open the disc image " + image.string() + ".";
    std::array<u8, 12> head{};
    if (std::fread(head.data(), 1, head.size(), disc.file.get()) != head.size())
        return image.string() + " is not a disc image.";
    const bool raw = head == sync_pattern;
    disc.stride = raw ? raw_sector_bytes : sector_bytes;
    disc.data_offset = raw ? raw_mode2_data_offset : 0;
    disc.sector_count = static_cast<u32>(std::min<std::uintmax_t>(size / disc.stride, maximum_sectors));
    return std::nullopt;
}

std::optional<std::string> open_volume() {
    std::array<u8, sector_bytes> descriptor{};
    if (!disc_read_sector(volume_descriptor_lba, descriptor.data()) || descriptor[0] != 1 ||
        std::memcmp(descriptor.data() + 1, "CD001", 5) != 0)
        return "This is not a disc image, or not of a data disc.";
    disc.root_lba = le32(descriptor.data() + 156 + 2);
    disc.root_size = le32(descriptor.data() + 156 + 10);
    return std::nullopt;
}

// The serial of the program SYSTEM.CNF boots: "cdrom:\\SLUS_001.58;1" is SLUS-00158.
// Empty when the file names none.
std::string boot_serial(std::string_view system_cnf) {
    constexpr std::size_t name_length = 11; // SLUS_001.58
    for (std::size_t at = 0; at + name_length <= system_cnf.size(); ++at) {
        const std::string_view name = system_cnf.substr(at, name_length);
        const auto digits = [&](std::size_t from, std::size_t count) {
            return std::ranges::all_of(name.substr(from, count), [](unsigned char c) { return std::isdigit(c) != 0; });
        };
        const bool letters =
            std::ranges::all_of(name.substr(0, 4), [](unsigned char c) { return std::isalpha(c) != 0; });
        if (!letters || name[4] != '_' || !digits(5, 3) || name[8] != '.' || !digits(9, 2))
            continue;
        std::string serial;
        for (const char c : std::string(name.substr(0, 4)))
            serial += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        return serial.append("-").append(name.substr(5, 3)).append(name.substr(9, 2));
    }
    return {};
}

std::optional<std::string> check_game() {
    u32 lba = 0, size = 0;
    std::array<u8, sector_bytes> sector{};
    if (!disc_find("SYSTEM.CNF", &lba, &size) || !disc_read_sector(lba, sector.data()))
        return "There is no SYSTEM.CNF on this disc, so it is not a PlayStation game's.";
    const std::string text(sector.begin(), sector.begin() + std::min(size, sector_bytes));
    const std::string serial = boot_serial(text);
    if (serial == wanted_serial)
        return std::nullopt;
    const auto *const other = std::ranges::find(other_discs, serial, &OtherDisc::serial);
    if (other != other_discs.end())
        return other->message;
    return "This is not King's Field (SLUS-00158)." + (serial.empty() ? "" : " This one is " + serial + ".");
}

std::optional<std::string> check_files() {
    for (const char *name : needed_files) {
        u32 lba = 0, size = 0;
        if (!disc_find(name, &lba, &size))
            return std::string("This disc has no ") + name + ". The image may be incomplete.";
        if (std::uint64_t(lba) + (std::uint64_t(size) + sector_bytes - 1) / sector_bytes > disc.sector_count)
            return std::string("The image ends before the end of ") + name + ". It may have been cut short.";
    }
    return std::nullopt;
}
}

std::optional<std::string> disc_open(const std::string &path) {
    disc = {};
    std::optional<std::string> problem = open_image(path);
    for (const auto step : {open_volume, check_game, check_files})
        if (!problem)
            problem = step();
    if (problem)
        disc = {};
    return problem;
}

bool disc_read_sector(u32 lba, u8 *destination) {
    if (!disc.file || lba >= disc.sector_count)
        return false;
    if (std::fseek(disc.file.get(), static_cast<long>(std::uint64_t(lba) * disc.stride + disc.data_offset), SEEK_SET) != 0)
        return false;
    return std::fread(destination, 1, sector_bytes, disc.file.get()) == sector_bytes;
}

bool disc_read_raw_sector(u32 lba, std::span<u8, disc_raw_sector_bytes> destination) {
    if (!disc.file || disc.stride != raw_sector_bytes || lba >= disc.sector_count)
        return false;
    if (std::fseek(disc.file.get(), static_cast<long>(std::uint64_t(lba) * disc.stride), SEEK_SET) != 0)
        return false;
    return std::fread(destination.data(), 1, destination.size(), disc.file.get()) == destination.size();
}

bool disc_find(const char *path, u32 *lba, u32 *size) {
    std::string name = path;
    if (name.rfind("cdrom:", 0) == 0 || name.rfind("CDROM:", 0) == 0)
        name = name.substr(6);
    std::replace(name.begin(), name.end(), '/', '\\');
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= name.size()) {
        const auto next = name.find('\\', start);
        const auto part = name.substr(start, next == std::string::npos ? std::string::npos : next - start);
        if (!part.empty())
            parts.push_back(part);
        if (next == std::string::npos)
            break;
        start = next + 1;
    }
    if (parts.empty())
        return false;
    if (parts.back().find(';') == std::string::npos)
        parts.back() += ";1";
    u32 directory_lba = disc.root_lba, directory_size = disc.root_size;
    std::array<u8, sector_bytes> sector{};
    for (std::size_t depth = 0; depth < parts.size(); ++depth) {
        const bool last = depth + 1 == parts.size();
        bool found = false;
        for (u32 offset = 0; offset < directory_size && !found; offset += sector_bytes) {
            if (!disc_read_sector(directory_lba + offset / sector_bytes, sector.data()))
                return false;
            for (u32 position = 0; position < sector_bytes;) {
                const u8 length = sector[position];
                if (length < directory_record_bytes || position + length > sector_bytes)
                    break;
                const u8 name_length = sector[position + 32];
                if (directory_record_bytes + name_length > length)
                    break;
                const char *record_name = reinterpret_cast<const char *>(sector.data() + position + 33);
                const bool is_directory = (sector[position + 25] & 2) != 0;
                if (upper_equal(parts[depth], record_name, name_length) && is_directory != last) {
                    directory_lba = le32(sector.data() + position + 2);
                    directory_size = le32(sector.data() + position + 10);
                    found = true;
                    break;
                }
                position += length;
            }
        }
        if (!found)
            return false;
    }
    *lba = directory_lba;
    *size = directory_size;
    return true;
}
}
