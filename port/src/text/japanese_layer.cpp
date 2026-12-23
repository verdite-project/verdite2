#include "japanese_layer.h"

#include <kf/text/hud_text.h>

#include <algorithm>

namespace kf::text {
namespace {
constexpr u32 checksum_seed = 0x12345678;
constexpr std::size_t word_bytes = 4;

u32 word_at(std::span<const u8> bytes, std::size_t at) {
    return bytes[at] | (u32{bytes[at + 1]} << 8) | (u32{bytes[at + 2]} << 16) | (u32{bytes[at + 3]} << 24);
}

// Of every whole word but the last.
u32 checksum_of(std::span<const u8> entry) {
    u32 sum = checksum_seed;
    for (std::size_t at = 0; at + (2 * word_bytes) <= entry.size(); at += word_bytes)
        sum += word_at(entry, at);
    return sum;
}

bool same_table(std::span<const u8> a, std::span<const u8> b) {
    if (a.size() < disc_sector_bytes || b.size() < disc_sector_bytes)
        return false;
    const std::size_t entries = a[0] | (std::size_t{a[1]} << 8), table_bytes = 2 * (entries + 2);
    return table_bytes <= disc_sector_bytes && std::ranges::equal(a.first(table_bytes), b.first(table_bytes));
}

// An entry's bytes; empty when it has none or lies past the archive.
template <typename Byte>
std::span<Byte> entry_of(std::span<Byte> archive, std::size_t entry) {
    const auto extent = archive_extent(archive, entry);
    if (!extent || (extent->first + extent->count) * disc_sector_bytes > archive.size())
        return {};
    return archive.subspan(extent->first * disc_sector_bytes, extent->count * disc_sector_bytes);
}

bool is_picture(std::span<const u8> entry) {
    constexpr u32 tim_id = 0x10;
    return entry.size() >= word_bytes && word_at(entry, 0) == tim_id;
}

void replace_differing(psx::DiscLayer &layer, const DiscImage &us, const DiscFile &file, std::span<const u8> changed) {
    std::array<u8, disc_data_bytes> own{};
    for (u32 i = 0; (std::size_t{i} + 1) * disc_data_bytes <= changed.size(); ++i) {
        const auto sector = changed.subspan(std::size_t{i} * disc_data_bytes).first<disc_data_bytes>();
        if (us.read_data(file.lba + i, own) && !std::ranges::equal(own, sector))
            std::ranges::copy(sector, layer.sectors[file.lba + i].begin());
    }
}

struct MoviePair {
    const char *us, *japanese;
};
constexpr std::array<MoviePair, 2> movies = {{{"OP/OP2.S", "OP/OP.S"}, {"OP/ED0.S", "OP/ED.S"}}};

std::optional<psx::DiscLayer::Range> movie_range(const DiscImage &us, const DiscImage &japanese,
                                                 const MoviePair &movie) {
    const auto own = us.find(movie.us), other = japanese.find(movie.japanese);
    if (!own || !other || other->sectors() > own->sectors())
        return std::nullopt;
    return psx::DiscLayer::Range{own->lba, own->sectors(), other->lba, other->sectors()};
}
} // namespace

bool has_good_checksum(std::span<const u8> entry) {
    return entry.size() >= word_bytes && entry.size() % word_bytes == 0 &&
           checksum_of(entry) == word_at(entry, entry.size() - word_bytes);
}

void write_checksum(std::span<u8> entry) {
    if (entry.size() < word_bytes)
        return;
    const u32 sum = checksum_of(entry);
    for (std::size_t i = 0; i < word_bytes; ++i)
        entry[entry.size() - word_bytes + i] = static_cast<u8>(sum >> (8 * i));
}

std::optional<std::vector<u8>> with_japanese_pictures(std::vector<u8> us_archive,
                                                      std::span<const u8> japanese_archive) {
    if (!same_table(us_archive, japanese_archive))
        return std::nullopt;
    const std::size_t entries = us_archive[0] | (std::size_t{us_archive[1]} << 8);
    for (std::size_t i = 0; i < entries; ++i) {
        const std::span<const u8> japanese = entry_of(japanese_archive, i);
        const std::span<u8> us = entry_of(std::span(us_archive), i);
        if (japanese.size() == us.size() && is_picture(japanese) && has_good_checksum(japanese))
            std::ranges::copy(japanese, us.begin());
    }
    return us_archive;
}

std::optional<std::vector<u8>> with_japanese_messages(std::vector<u8> us_archive,
                                                      std::span<const u8> japanese_archive) {
    const std::span<u8> us = entry_of(std::span(us_archive), shared_pages_entry);
    const std::span<const u8> japanese = entry_of(japanese_archive, shared_pages_entry);
    const auto us_pixels = video_block_pixels(us, hud_page_x, hud_page_y);
    const auto japanese_pixels = video_block_pixels(japanese, hud_page_x, hud_page_y);
    if (!us_pixels || !japanese_pixels || us_pixels->count != japanese_pixels->count)
        return std::nullopt;
    std::ranges::copy(japanese.subspan(japanese_pixels->first, japanese_pixels->count),
                      us.subspan(us_pixels->first).begin());
    write_checksum(us);
    return us_archive;
}

JapaneseLayer japanese_layer(const DiscImage &us, const DiscImage &japanese) {
    JapaneseLayer built;
    struct Archive {
        const char *path;
        std::optional<std::vector<u8>> (*changed)(std::vector<u8>, std::span<const u8>);
    };
    constexpr std::array<Archive, 3> archives = {{{"CD/COM/TALK.T", with_japanese_pictures},
                                                  {"CD/COM/ITEM.T", with_japanese_pictures},
                                                  {"CD/COM/FDAT.T", with_japanese_messages}}};
    for (const Archive &archive : archives) {
        const auto file = us.find(archive.path);
        const auto changed = file ? archive.changed(us.read_file(archive.path), japanese.read_file(archive.path))
                                  : std::nullopt;
        if (changed)
            replace_differing(built.layer, us, *file, *changed);
        else
            built.left_out.emplace_back(archive.path);
    }
    for (const MoviePair &movie : movies)
        if (const auto range = movie_range(us, japanese, movie))
            built.layer.ranges.push_back(*range);
        else
            built.left_out.emplace_back(movie.us);
    return built;
}
} // namespace kf::text
