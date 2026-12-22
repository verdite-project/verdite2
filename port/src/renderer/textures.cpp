#include <kf/renderer/constants.h>
#include <kf/renderer/textures.h>

#include <algorithm>
#include <utility>

namespace kf {
namespace {
constexpr std::size_t texture_word_count = std::size_t{texture_store_width} * texture_store_height;
constexpr std::size_t change_capacity = 256;

std::size_t word_index(int x, int y) {
    const auto column = static_cast<std::size_t>(x & (texture_store_width - 1));
    const auto row = static_cast<std::size_t>(y & (texture_store_height - 1));
    return row * texture_store_width + column;
}

bool wraps(const TextureArea &area) {
    return area.x < 0 || area.y < 0 || area.x + area.width > texture_store_width ||
           area.y + area.height > texture_store_height;
}
} // namespace

TextureSource texture_source_from_selectors(u16 tpage, u16 clut) {
    TextureSource source{};
    source.x = static_cast<u16>((tpage & texture_page_x_mask) * texture_page_x_stride);
    source.y = static_cast<u16>((tpage & texture_page_y_mask) * texture_page_y_scale);
    const int format = (tpage >> texture_format_shift) & texture_format_mask;
    source.format = format == 0 ? TextureFormat::Indexed4 : format == 1 ? TextureFormat::Indexed8 : TextureFormat::Direct16;
    source.palette_x = static_cast<u16>((clut & palette_x_mask) * palette_x_stride);
    source.palette_y = static_cast<u16>((clut >> palette_y_shift) & (texture_store_height - 1));
    return source;
}

bool areas_overlap(const TextureArea &a, const TextureArea &b) {
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

bool texture_reads(const TextureSource &source, const TextureArea &area) {
    if (wraps(area))
        return true;
    const int page_words = texture_page_extent >> (2 - static_cast<int>(source.format));
    const TextureArea page = {source.x, source.y, page_words, texture_page_extent};
    if (wraps(page) || areas_overlap(page, area))
        return true;
    if (source.format == TextureFormat::Direct16)
        return false;
    const TextureArea palette = {source.palette_x, source.palette_y, source.format == TextureFormat::Indexed4 ? 16 : 256, 1};
    return wraps(palette) || areas_overlap(palette, area);
}

TextureStore::TextureStore() : words_(std::make_shared<std::vector<u16>>(texture_word_count)) {}

void TextureStore::write(const TextureArea &area, std::span<const u16> words) {
    if (area.width <= 0 || area.height <= 0 ||
        words.size() < static_cast<std::size_t>(area.width) * static_cast<std::size_t>(area.height))
        return;
    if (words_.use_count() > 1)
        words_ = std::make_shared<std::vector<u16>>(*words_);
    std::size_t next = 0;
    for (int row = 0; row < area.height; ++row)
        for (int column = 0; column < area.width; ++column)
            (*words_)[word_index(area.x + column, area.y + row)] = words[next++];
    changes_.push_back({++generation_, area});
    if (changes_.size() > change_capacity)
        changes_.pop_front();
}

std::vector<u16> TextureStore::read(const TextureArea &area) const {
    std::vector<u16> out;
    if (area.width <= 0 || area.height <= 0)
        return out;
    out.reserve(static_cast<std::size_t>(area.width) * static_cast<std::size_t>(area.height));
    for (int row = 0; row < area.height; ++row)
        for (int column = 0; column < area.width; ++column)
            out.push_back((*words_)[word_index(area.x + column, area.y + row)]);
    return out;
}

std::optional<std::vector<TextureArea>> TextureStore::changes(std::uint64_t after, std::uint64_t up_to) const {
    std::vector<TextureArea> out;
    if (after == up_to)
        return out;
    if (after > up_to || changes_.empty() || changes_.front().generation > after + 1)
        return std::nullopt;
    for (const Change &change : changes_)
        if (change.generation > after && change.generation <= up_to)
            out.push_back(change.area);
    return out;
}

bool texture_decode(Image *image, TextureSource source, std::span<const u16> words) {
    if (words.size() < texture_word_count || source.format > TextureFormat::Direct16)
        return false;
    Image decoded{texture_page_extent, texture_page_extent, {}};
    decoded.rgba.resize(std::size_t{texture_page_extent} * texture_page_extent * 4);
    const int pixels_per_word = 4 >> static_cast<int>(source.format);
    const int bits = source.format == TextureFormat::Indexed4 ? 4 : 8;
    std::size_t at = 0;
    for (int y = 0; y < texture_page_extent; ++y) {
        for (int x = 0; x < texture_page_extent; ++x) {
            u16 value = words[word_index(source.x + x / pixels_per_word, source.y + y)];
            if (source.format != TextureFormat::Direct16) {
                const int index = (value >> ((x % pixels_per_word) * bits)) & ((1 << bits) - 1);
                value = words[word_index(source.palette_x + index, source.palette_y)];
            }
            for (int channel = 0; channel < 3; ++channel) {
                const int component = (value >> (channel * color5_bits)) & color5_max;
                decoded.rgba[at++] =
                    static_cast<u8>((component << color5_color8_shift) | (component >> color5_replication_shift));
            }
            const bool semitransparent = (value & texture_semitransparent_bit) != 0;
            decoded.rgba[at++] = static_cast<u8>(value == 0         ? 0
                                                 : semitransparent ? texture_alpha_semitransparent_marker
                                                                   : texture_alpha_opaque_marker);
        }
    }
    *image = std::move(decoded);
    return true;
}
} // namespace kf
