#include <kf/text/hud_text.h>
#include <kf/text/menu_text.h>

#include <algorithm>

namespace kf::text {
namespace {
constexpr int page_size = 256;
constexpr int column_width = 128, row_height = 14, rows = 18;
constexpr int message_width = 127; // what the game draws of a column
constexpr std::size_t gold_message = 21; // drawn after its number, so from its cell's left

struct SetLine {
    std::vector<int> cell_x;
    int first = 0, end = 0; // its ink's extent
};

// Takes pixels out of a line's advances until it fits.
class Tightener {
public:
    Tightener(std::vector<int> &advances, int excess) : advances_(advances), excess_(excess) {}

    void narrow_spaces(std::u16string_view line, int narrowest) {
        for (std::size_t i = 0; i < line.size() && excess_ > 0; ++i) {
            if (line[i] != u' ')
                continue;
            const int cut = std::min(excess_, std::max(0, advances_[i] - narrowest));
            advances_[i] -= cut;
            excess_ -= cut;
        }
    }
    // A pixel out of as few of these gaps as it takes, spread along the line.
    void narrow_gaps(const std::vector<std::size_t> &gaps) {
        const auto count = std::min(static_cast<std::size_t>(std::max(excess_, 0)), gaps.size());
        for (std::size_t i = 0; i < count; ++i)
            --advances_[gaps[((2 * i) + 1) * gaps.size() / (2 * count)]];
        excess_ -= static_cast<int>(count);
    }

private:
    std::vector<int> &advances_;
    int excess_;
};

SetLine measure(const Font &menu, std::u16string_view line, std::vector<int> cell_x) {
    SetLine set{std::move(cell_x)};
    bool any = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] == u' ' || !menu.glyph(line[i]))
            continue;
        const int start = set.cell_x[i] + menu.left(line[i]), end = start + menu.width(line[i]);
        set.first = any ? std::min(set.first, start) : start;
        set.end = any ? std::max(set.end, end) : end;
        any = true;
    }
    return set;
}

SetLine set_proportionally(const Font &menu, std::u16string_view line) {
    constexpr int narrow_space = 3, least_space = 1;
    const auto inked = [&](std::size_t i) { return line[i] != u' ' && menu.glyph(line[i]); };
    std::vector<int> advances;
    std::vector<std::size_t> gaps; // letters with a clear pixel before the next letter
    int width = 0, pen = 0;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const bool last = i + 1 == line.size();
        advances.push_back(menu.advance(line[i]) + (last ? 0 : menu.kern(line[i], line[i + 1])));
        if (inked(i))
            width = pen + menu.width(line[i]);
        if (!last && inked(i) && inked(i + 1) && advances[i] - menu.width(line[i]) >= 1)
            gaps.push_back(i);
        pen += advances[i];
    }
    Tightener tighten(advances, width - message_width);
    tighten.narrow_spaces(line, narrow_space);
    tighten.narrow_gaps(gaps);
    tighten.narrow_spaces(line, least_space);

    std::vector<int> cell_x;
    pen = 0;
    for (std::size_t i = 0; i < line.size(); ++i) {
        cell_x.push_back(line[i] == u' ' ? pen : pen - menu.left(line[i]));
        pen += advances[i];
    }
    return measure(menu, line, std::move(cell_x));
}

SetLine set_line(const Font &menu, std::u16string_view line, LetterSpacing spacing) {
    if (spacing == LetterSpacing::proportional)
        return set_proportionally(menu, line);
    std::vector<int> cell_x(line.size());
    for (std::size_t i = 0; i < line.size(); ++i)
        cell_x[i] = static_cast<int>(i) * menu_advance;
    return measure(menu, line, std::move(cell_x));
}

std::array<u8, 16> colour_map(const Palette &from, const Palette &to) {
    std::array<u8, 16> map{};
    for (std::size_t i = 1; i < map.size(); ++i)
        map[i] = nearest_colour(to, rgb_of(from[i]));
    return map;
}

// left is where the message's cell starts; the ink never leaves the cell.
void draw_letter(IndexedImage &page, const Glyph &glyph, int x, int top, int left, const std::array<u8, 16> &colours) {
    for (int row = 0; row < std::min(glyph.height, row_height); ++row)
        for (int column = 0; column < glyph.width; ++column) {
            const u8 pixel = glyph.at(column, row);
            const int to = x + column;
            if (pixel != 0 && to >= left && to < left + message_width)
                page.at(to, top + row) = colours[pixel & 15];
        }
}
} // namespace

IndexedImage letter_hud_page(const HudMessages &messages, const Font &menu, const Palette &menu_palette,
                             const Palette &page_palette, LetterSpacing spacing) {
    IndexedImage page{page_size, page_size, std::vector<u8>(static_cast<std::size_t>(page_size * page_size)),
                      page_palette};
    const std::array<u8, 16> colours = colour_map(menu_palette, page_palette);
    for (std::size_t id = 0; id < messages.size(); ++id) {
        std::u16string message(messages[id]);
        std::ranges::replace(message, u'’', u'\'');
        const SetLine line = set_line(menu, message, spacing);
        const int left = static_cast<int>(id / rows) * column_width, top = static_cast<int>(id % rows) * row_height;
        const int spare = std::max(0, message_width - (line.end - line.first));
        const int start = left - line.first + (id == gold_message ? 0 : spare / 2);
        for (std::size_t i = 0; i < message.size(); ++i)
            if (const Glyph *glyph = menu.glyph(message[i]); glyph && message[i] != u' ')
                draw_letter(page, *glyph, start + line.cell_x[i], top, left, colours);
    }
    return page;
}
} // namespace kf::text
