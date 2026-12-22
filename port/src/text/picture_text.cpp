#include <kf/text/picture_text.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace kf::text {
namespace {
// The room a line has: 31 dialogue cells from the left, 27 sign cells centred.
constexpr int dialogue_width = 31 * 8, card_width = 27 * 9;
constexpr int dialogue_pitch = 14, card_pitch = 17; // from line to line, before the font's own gap
constexpr int dialogue_left = 4;

bool wide(char16_t letter) { return letter == u'←' || letter == u'→'; } // two cells

// Where each letter's cell starts, from the line's start.
struct LaidLine {
    std::vector<int> cell_x;
    int width = 0;
};
LaidLine lay_line(std::u16string_view line, const LineSetting &setting) {
    LaidLine laid;
    if (setting.spacing == LetterSpacing::proportional) {
        PlacedLine placed = setting.font.place(line);
        laid.width = placed.width;
        for (std::size_t i = 0; i < line.size(); ++i)
            laid.cell_x.push_back(placed.ink_x[i] - (line[i] == u' ' ? 0 : setting.font.left(line[i])));
        return laid;
    }
    for (const char16_t letter : line) {
        laid.cell_x.push_back(laid.width);
        laid.width += setting.font.cell_width() * (wide(letter) ? 2 : 1);
    }
    return laid;
}

int width_of(std::u16string_view line, const LineSetting &setting) { return lay_line(line, setting).width; }

std::vector<std::u16string_view> parted(std::u16string_view text, char16_t at) {
    std::vector<std::u16string_view> parts;
    for (std::size_t start = 0;;) {
        const std::size_t end = text.find(at, start);
        parts.push_back(text.substr(start, end - start));
        if (end == std::u16string_view::npos)
            return parts;
        start = end + 1;
    }
}

// One paragraph's lines, as many words on each as fit; a word wider than a
// line is cut.
std::vector<std::u16string> wrap(std::u16string_view paragraph, const LineSetting &setting, int width) {
    std::vector<std::u16string> lines;
    std::u16string line;
    const auto end_line = [&] { lines.push_back(std::exchange(line, {})); };
    for (std::u16string_view word : parted(paragraph, u' ')) {
        if (word.empty())
            continue;
        while (word.size() > 1 && width_of(word, setting) > width) {
            std::size_t fits = word.size() - 1;
            while (fits > 1 && width_of(word.substr(0, fits), setting) > width)
                --fits;
            if (!line.empty())
                end_line();
            lines.emplace_back(word.substr(0, fits));
            word.remove_prefix(fits);
        }
        const std::u16string longer = line.empty() ? std::u16string(word) : line + u' ' + std::u16string(word);
        if (!line.empty() && width_of(longer, setting) > width) {
            end_line();
            line = word;
        } else {
            line = longer;
        }
    }
    end_line();
    return lines;
}

// The narrowest width that takes no more lines than the whole room does, so a
// card's lines come out even.
int balanced_width(std::u16string_view paragraph, const LineSetting &setting) {
    const std::size_t lines = wrap(paragraph, setting, card_width).size();
    int narrow = 1, enough = card_width;
    while (narrow < enough) {
        const int middle = std::midpoint(narrow, enough);
        if (wrap(paragraph, setting, middle).size() == lines)
            enough = middle;
        else
            narrow = middle + 1;
    }
    return enough;
}

// The palette entry for each strength of ink (0 to 255): the closest in
// brightness among the colours the picture's letters use.
struct PictureColours {
    u8 background = 0;
    std::array<u8, 256> ink{};
};
PictureColours colours_of(const IndexedImage &picture) {
    std::array<int, 16> uses{};
    for (const u8 pixel : picture.pixels)
        ++uses[pixel & 15];
    PictureColours colours;
    colours.background = static_cast<u8>(std::ranges::max_element(uses) - uses.begin());

    const auto brightness = [&](std::size_t i) { return brightness_of(picture.palette[i]); };
    std::size_t main = uses.size();
    for (std::size_t i = 0; i < uses.size(); ++i)
        if (i != colours.background && uses[i] > 0 && (main == uses.size() || uses[i] > uses[main]))
            main = i;
    if (main == uses.size()) { // an empty picture: the brightest colour
        main = colours.background == 0 ? 1 : 0;
        for (std::size_t i = 0; i < uses.size(); ++i)
            if (i != colours.background && brightness(i) > brightness(main))
                main = i;
    }
    // The odd stray pixel's colour is not a letter's.
    std::vector<std::size_t> shades;
    double brightest = 0;
    for (std::size_t i = 0; i < uses.size(); ++i) {
        if (i != main && (i == colours.background || uses[i] == 0))
            continue;
        brightest = std::max(brightest, brightness(i));
        if (uses[i] * 50 >= uses[main])
            shades.push_back(i);
    }
    if (brightest <= 0)
        brightest = 1;
    for (std::size_t strength = 0; strength < colours.ink.size(); ++strength) {
        const auto distance = [&](std::size_t i) {
            return std::fabs((brightness(i) / brightest) - (static_cast<double>(strength) / 255.0));
        };
        const auto nearest = std::ranges::min_element(
            shades, [&](std::size_t a, std::size_t b) { return distance(a) < distance(b); });
        colours.ink[strength] = static_cast<u8>(*nearest);
    }
    return colours;
}

void draw_glyph(std::vector<u8> &pixels, const Glyph &glyph, int left, int top, const PictureColours &colours) {
    for (int y = 0; y < glyph.height; ++y)
        for (int x = 0; x < glyph.width; ++x) {
            const int to_x = left + x, to_y = top + y;
            const int ink = glyph.at(x, y);
            if (ink == 0 || to_x < 0 || to_y < 0 || to_x >= picture_size || to_y >= picture_size)
                continue;
            const int strength = std::min(255, ((ink * 255) + (full_ink / 2)) / full_ink);
            pixels[(static_cast<std::size_t>(to_y) * picture_size) + to_x] =
                colours.ink[static_cast<std::size_t>(strength)];
        }
}

int line_left(int line_width, const LineSetting &setting) {
    if (setting.style == PictureStyle::card)
        return (picture_size - line_width) / 2;
    // Proportional letters start at their ink, a pixel into the cell.
    return dialogue_left + (setting.spacing == LetterSpacing::proportional ? 1 : 0);
}
} // namespace

PictureStyle picture_style(int archive, int entry) {
    constexpr int first_description = 240, last_description = 478;
    const bool dialogue = archive == talk_archive || (entry >= first_description && entry <= last_description);
    return dialogue ? PictureStyle::dialogue : PictureStyle::card;
}

std::vector<std::u16string> picture_lines(std::u16string_view text, const LineSetting &setting) {
    std::vector<std::u16string> lines;
    for (const std::u16string_view paragraph : parted(text, u'\n')) {
        const int width = setting.style == PictureStyle::card ? balanced_width(paragraph, setting) : dialogue_width;
        std::ranges::move(wrap(paragraph, setting, width), std::back_inserter(lines));
    }
    return lines;
}

std::vector<u8> letter_picture(const IndexedImage &picture, std::u16string_view text, const LineSetting &setting) {
    const PictureColours colours = colours_of(picture);
    const std::vector<std::u16string> lines = picture_lines(text, setting);
    // Letters made taller push the lines apart.
    const int pitch = (setting.style == PictureStyle::card ? card_pitch : dialogue_pitch) +
                      (setting.font.tallest() - setting.font.cell_height()) + setting.font.line_gap();
    std::vector<u8> pixels(static_cast<std::size_t>(picture_size * picture_size), colours.background);
    int top = (picture_size - (pitch * static_cast<int>(lines.size()))) / 2;
    for (const std::u16string &line : lines) {
        const LaidLine laid = lay_line(line, setting);
        const int left = line_left(laid.width, setting);
        for (std::size_t i = 0; i < line.size(); ++i)
            if (const Glyph *glyph = setting.font.glyph(line[i]); glyph && line[i] != u' ')
                draw_glyph(pixels, *glyph, left + laid.cell_x[i], top, colours);
        top += pitch;
    }
    return pixels;
}
} // namespace kf::text
