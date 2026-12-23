#include "disc_layer.h"
#include "runtime.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

// The disc in the drive: the player's image, and what is laid over it.

namespace kf::psx {
namespace {
struct Drive {
    std::optional<DiscImage> disc;
    DiscLayer layer;
};
Drive drive;

// The files the port reads. A dump cut short still opens, and would fail hours in.
constexpr std::array needed_files = {
    "CD\\COM\\FDAT.T", "CD\\COM\\ITEM.T", "CD\\COM\\MO.T",  "CD\\COM\\RTIM.T", "CD\\COM\\RTMD.T",
    "CD\\COM\\TALK.T", "CD\\COM\\VAB.T",  "OP\\OP.D",         "OP\\OP0.S",        "OP\\OP1.S",
    "OP\\OP2.S",        "OP\\ED0.S",        "OP\\ED1.S"};

constexpr std::string_view wanted_serial = "SLUS-00158";
constexpr const char *japanese_disc =
    "This is the Japanese King's Field II. The port needs the US disc, SLUS-00158 (King's Field), as its "
    "main disc. To play in Japanese, put this one in the US disc's folder and choose Japanese in the settings.";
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

// The serial of the program SYSTEM.CNF boots: "cdrom:\\SLUS_001.58;1" is SLUS-00158.
// Empty when the file names none.
std::string boot_serial(const std::string &system_cnf) {
    constexpr std::size_t name_length = 11; // SLUS_001.58
    for (std::size_t at = 0; at + name_length <= system_cnf.size(); ++at) {
        const std::string_view name = std::string_view(system_cnf).substr(at, name_length);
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

std::optional<std::string> check_game(const DiscImage &disc) {
    const std::vector<u8> system_cnf = disc.read_file("SYSTEM.CNF");
    if (system_cnf.empty())
        return "There is no SYSTEM.CNF on this disc, so it is not a PlayStation game's.";
    const std::string serial = boot_serial({system_cnf.begin(), system_cnf.end()});
    if (serial == wanted_serial)
        return std::nullopt;
    const auto *const other = std::ranges::find(other_discs, serial, &OtherDisc::serial);
    if (other != other_discs.end())
        return other->message;
    return "This is not King's Field (SLUS-00158)." + (serial.empty() ? "" : " This one is " + serial + ".");
}

std::optional<std::string> check_files(const DiscImage &disc) {
    for (const char *name : needed_files) {
        const auto file = disc.find(name);
        if (!file)
            return std::string("This disc has no ") + name + ". The image may be incomplete.";
        if (std::uint64_t{file->lba} + file->sectors() > disc.sector_count())
            return std::string("The image ends before the end of ") + name + ". It may have been cut short.";
    }
    return std::nullopt;
}

const DiscLayer::Range *range_at(u32 lba) {
    const auto at = std::ranges::find_if(drive.layer.ranges, [lba](const DiscLayer::Range &range) {
        return lba >= range.first && lba - range.first < range.count;
    });
    return at != drive.layer.ranges.end() ? &*at : nullptr;
}
} // namespace

std::optional<std::string> disc_open(const std::string &path) {
    drive = {};
    auto opened = DiscImage::open(path);
    if (auto *problem = std::get_if<std::string>(&opened))
        return std::move(*problem);
    auto disc = std::get<DiscImage>(std::move(opened));
    for (const auto check : {check_game, check_files})
        if (auto problem = check(disc))
            return problem;
    drive.disc.emplace(std::move(disc));
    return std::nullopt;
}

const DiscImage *disc_in_drive() { return drive.disc ? &*drive.disc : nullptr; }

void disc_lay_over(DiscLayer layer) { drive.layer = std::move(layer); }

bool disc_read_sector(u32 lba, u8 *destination) {
    const std::span<u8, disc_data_bytes> to(destination, disc_data_bytes);
    if (const auto replaced = drive.layer.sectors.find(lba); replaced != drive.layer.sectors.end()) {
        std::ranges::copy(replaced->second, to.begin());
        return true;
    }
    if (const DiscLayer::Range *range = range_at(lba)) {
        const u32 at = lba - range->first;
        if (at < range->source_count)
            return drive.layer.source && drive.layer.source->read_data(range->source_first + at, to);
        std::ranges::fill(to, u8{0});
        return true;
    }
    return drive.disc && drive.disc->read_data(lba, to);
}

bool disc_read_raw_sector(u32 lba, std::span<u8, disc_raw_sector_bytes> destination) {
    if (const DiscLayer::Range *range = range_at(lba)) {
        const u32 at = lba - range->first;
        if (at < range->source_count)
            return drive.layer.source && drive.layer.source->read_raw(range->source_first + at, destination);
        std::ranges::fill(destination, u8{0});
        return true;
    }
    if (drive.layer.sectors.contains(lba))
        return false; // only its data is known
    return drive.disc && drive.disc->read_raw(lba, destination);
}

bool disc_find(const char *path, u32 *lba, u32 *size) {
    const auto file = drive.disc ? drive.disc->find(path) : std::nullopt;
    if (!file)
        return false;
    *lba = file->lba;
    *size = file->bytes;
    return true;
}
} // namespace kf::psx
