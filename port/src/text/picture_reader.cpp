#include <kf/text/picture_reader.h>

#include "disc_letters.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <vector>

namespace kf::text {
namespace {
constexpr std::size_t widest_letter = 18;

struct FontCells {
    int width, height; // of a letter's cell; a line is as high as its cells
};
constexpr FontCells cells_of(DiscFont font) { return font == DiscFont::sign ? FontCells{9, 17} : FontCells{8, 14}; }

// ---- One line of a picture, a column at a time
// -----------------------------------------------------------------------
using Columns = std::vector<u32>; // bit y: ink in the line's row y

struct Box {
    int x, y, width, height;
};
// Rows outside the picture are blank.
Columns columns_of(const IndexedImage &picture, const Box &line, u8 background) {
    Columns columns(static_cast<std::size_t>(line.width));
    for (int row = std::max(0, -line.y); row < line.height && line.y + row < picture.height; ++row)
        for (int x = 0; x < line.width; ++x)
            if (picture.at(line.x + x, line.y + row) != background)
                columns[static_cast<std::size_t>(x)] |= 1U << row;
    return columns;
}

constexpr std::uint64_t no_columns = 0xcbf29ce484222325;
// disc_letters.cpp was written with the same sum.
constexpr std::uint64_t shape_code(std::uint64_t before, u32 column) {
    const std::uint64_t mixed = (before ^ column) * 0x100000001b3;
    return mixed ^ (mixed >> 29);
}

struct Match {
    const DiscLetter *letter = nullptr;
    std::size_t width = 0;
};
const DiscLetter *letter_of(DiscFont font, std::uint64_t shape) {
    const auto letters = disc_letters(font);
    const auto at = std::ranges::lower_bound(letters, shape, {}, &DiscLetter::shape);
    return at != letters.end() && at->shape == shape ? &*at : nullptr;
}

// The widest letter the columns start with.
Match match_at_start(DiscFont font, std::span<const u32> columns) {
    Match match;
    std::uint64_t shape = no_columns;
    for (std::size_t i = 0; i < std::min(columns.size(), widest_letter); ++i) {
        shape = shape_code(shape, columns[i]);
        if (columns[i] != 0)
            if (const DiscLetter *letter = letter_of(font, shape))
                match = {letter, i + 1};
    }
    return match;
}

// The letter that is exactly these columns, once `wrong` more of their pixels are turned over.
// first_bit: pixels before it were tried by the caller.
const DiscLetter *match_mended(DiscFont font, std::span<u32> columns, int height, int wrong, int first_bit) {
    if (wrong == 0) {
        if (columns.front() == 0 || columns.back() == 0)
            return nullptr;
        std::uint64_t shape = no_columns;
        for (const u32 column : columns)
            shape = shape_code(shape, column);
        return letter_of(font, shape);
    }
    for (int bit = first_bit; bit < static_cast<int>(columns.size()) * height; ++bit) {
        u32 &column = columns[static_cast<std::size_t>(bit / height)];
        const u32 pixel = 1U << (bit % height);
        column ^= pixel;
        const DiscLetter *letter = match_mended(font, columns, height, wrong - 1, bit + 1);
        column ^= pixel;
        if (letter != nullptr)
            return letter;
    }
    return nullptr;
}

struct Mended {
    const DiscLetter *letter;
    std::size_t width; // columns taken
    int missing;       // columns of the letter lost before the first
};
std::optional<Mended> mend_at_start(DiscFont font, std::span<const u32> columns, int height) {
    constexpr int most_wrong = 2;
    constexpr std::size_t narrowest = 2, widest = 9; // the arrows are never mended
    for (int wrong = 1; wrong <= most_wrong; ++wrong)
        for (const int missing : {0, 1})
            for (std::size_t width = widest; width >= narrowest; --width) {
                const std::size_t taken = width - static_cast<std::size_t>(missing);
                if (taken > columns.size())
                    continue;
                Columns letter(static_cast<std::size_t>(missing));
                std::ranges::copy(columns.first(taken), std::back_inserter(letter));
                if (const DiscLetter *found = match_mended(font, letter, height, wrong, 0))
                    return Mended{found, taken, missing};
            }
    return std::nullopt;
}

// ---- The letters on a line
// ----------------------------------------------------------------------------------------------
struct PlacedLetter {
    char16_t letter;
    int x;     // where its cell starts; its ink, in the message font
    int width; // its ink's
};
struct LineRead {
    std::vector<PlacedLetter> letters;
    int unread = 0; // shapes that are no letter
};

enum class Damage { counts_as_unread, mended };
// The letter the columns start with; its width is what it takes of them.
std::optional<PlacedLetter> letter_at_start(DiscFont font, std::span<const u32> columns, Damage damage) {
    if (const Match match = match_at_start(font, columns); match.letter != nullptr)
        return PlacedLetter{match.letter->letter, -match.letter->bearing, static_cast<int>(match.width)};
    if (damage == Damage::counts_as_unread)
        return std::nullopt;
    const auto mended = mend_at_start(font, columns, cells_of(font).height);
    if (!mended)
        return std::nullopt;
    return PlacedLetter{mended->letter->letter, -mended->missing - mended->letter->bearing,
                        static_cast<int>(mended->width)};
}

// Only a stop is whole where the picture's right edge cuts every other letter off.
bool fits_at_edge(char16_t letter) { return letter == u'.' || letter == u','; }

LineRead read_line(DiscFont font, std::span<const u32> line, Damage damage) {
    constexpr std::size_t edge = 5; // columns; no letter starting in them is whole
    LineRead read;
    for (std::size_t x = 0; x < line.size();) {
        if (line[x] == 0) {
            ++x;
            continue;
        }
        const auto rest = line.subspan(x);
        auto placed = letter_at_start(font, rest, damage);
        const bool at_edge = font != DiscFont::message && rest.size() <= edge;
        if (at_edge && !(placed && fits_at_edge(placed->letter)))
            break;
        if (placed) {
            placed->x += static_cast<int>(x);
            read.letters.push_back(*placed);
            x += static_cast<std::size_t>(placed->width);
            continue;
        }
        ++read.unread;
        while (x < line.size() && line[x] != 0)
            ++x;
    }
    return read;
}

bool is_arrow(char16_t letter) { return letter == u'←' || letter == u'→'; } // two cells wide

std::u16string text_in_cells(const LineRead &line, int cell_width) {
    std::u16string text;
    int end = line.letters.empty() ? 0 : line.letters.front().x;
    for (const PlacedLetter &placed : line.letters) {
        const int gap = std::max(0, placed.x - end);
        text.append(static_cast<std::size_t>((gap + cell_width / 2) / cell_width), u' ');
        text += placed.letter;
        end = placed.x + cell_width * (is_arrow(placed.letter) ? 2 : 1);
    }
    return text;
}

std::u16string text_by_gaps(const LineRead &line) {
    constexpr int least_space = 4;
    std::u16string text;
    int end = line.letters.empty() ? 0 : line.letters.front().x;
    for (const PlacedLetter &placed : line.letters) {
        if (placed.x - end >= least_space)
            text += u' ';
        text += placed.letter;
        end = placed.x + placed.width;
    }
    return text;
}

// ---- The sign font's capital I, which has the small l's shape
// ----------------------------------------------------------
bool is_capital(char16_t c) { return c >= u'A' && c <= u'Z'; }

void put_capital_i(std::span<char16_t> word) {
    constexpr std::u16string_view after_small_l = u"aeiouy";
    const auto capital_or_l = [](char16_t c) { return is_capital(c) || c == u'l'; };
    const bool all_capitals = word.size() != 2 && std::ranges::all_of(word, capital_or_l);
    if (all_capitals)
        std::ranges::replace(word, u'l', u'I');
    else if (word.front() == u'l' && after_small_l.find(word[1]) == std::u16string_view::npos)
        word.front() = u'I';
}

void put_capital_is(std::u16string &text) {
    const auto in_word = [](char16_t c) { return is_capital(c) || (c >= u'a' && c <= u'z'); };
    for (auto at = text.begin(); at != text.end();) {
        const auto start = std::find_if(at, text.end(), in_word);
        at = std::find_if_not(start, text.end(), in_word);
        if (start != at)
            put_capital_i({start, at});
    }
}

// ---- A whole picture
// ----------------------------------------------------------------------------------------------------
struct Rows {
    int first, last;
};
std::optional<Rows> inked_rows(const IndexedImage &picture, u8 background) {
    const auto is_ink = [background](u8 pixel) { return pixel != background; };
    const auto first = std::ranges::find_if(picture.pixels, is_ink);
    if (first == picture.pixels.end())
        return std::nullopt;
    const auto last = std::find_if(picture.pixels.rbegin(), picture.pixels.rend(), is_ink);
    return Rows{static_cast<int>(first - picture.pixels.begin()) / picture.width,
                static_cast<int>(picture.pixels.rend() - last - 1) / picture.width};
}

// Where the picture's lines are taken to be, and in which font.
struct Setting {
    DiscFont font;
    int top, lines;
};
std::vector<LineRead> read_lines(const IndexedImage &picture, u8 background, const Setting &setting, Damage damage) {
    const int height = cells_of(setting.font).height;
    std::vector<LineRead> lines;
    for (int line = 0; line < setting.lines; ++line) {
        const Box box{0, setting.top + line * height, picture.width, height};
        lines.push_back(read_line(setting.font, columns_of(picture, box, background), damage));
    }
    return lines;
}

int unread_in(std::span<const LineRead> lines) {
    int unread = 0;
    for (const LineRead &line : lines)
        unread += line.unread;
    return unread;
}

// The font and the top with which most of it can be read: only the right ones give letters.
Setting best_setting(const IndexedImage &picture, u8 background, const Rows &inked) {
    Setting best{DiscFont::dialogue, inked.first, 0};
    std::ptrdiff_t best_score = PTRDIFF_MIN;
    for (const DiscFont font : {DiscFont::dialogue, DiscFont::sign}) {
        const int height = cells_of(font).height;
        for (int top = inked.first; top > inked.first - height; --top) {
            const Setting setting{font, top, (inked.last - top) / height + 1};
            std::ptrdiff_t score = 0;
            for (const LineRead &line : read_lines(picture, background, setting, Damage::counts_as_unread))
                score += std::ssize(line.letters) - std::ptrdiff_t{4} * line.unread;
            if (score > best_score) {
                best_score = score;
                best = setting;
            }
        }
    }
    return best;
}

u8 most_used(const IndexedImage &picture) {
    std::array<int, 16> uses{};
    for (const u8 pixel : picture.pixels)
        ++uses.at(pixel & 15);
    return static_cast<u8>(std::ranges::max_element(uses) - uses.begin());
}
} // namespace

std::optional<std::u16string> read_picture(const IndexedImage &picture) {
    const u8 background = most_used(picture);
    const auto inked = inked_rows(picture, background);
    if (!inked)
        return std::nullopt;
    const Setting setting = best_setting(picture, background, *inked);
    const std::vector<LineRead> lines = read_lines(picture, background, setting, Damage::mended);
    if (unread_in(lines) != 0)
        return std::nullopt;
    std::u16string text;
    for (const LineRead &line : lines) {
        if (&line != &lines.front())
            text += u'\n';
        text.append(text_in_cells(line, cells_of(setting.font).width));
    }
    if (setting.font == DiscFont::sign)
        put_capital_is(text);
    return text;
}

std::array<std::u16string, hud_message_count> read_hud_page(const IndexedImage &page) {
    constexpr int column_width = 128, rows = 18;
    const int height = cells_of(DiscFont::message).height;
    std::array<std::u16string, hud_message_count> messages;
    if (page.width < 2 * column_width || page.height < rows * height)
        return messages;
    for (std::size_t id = 0; id < messages.size(); ++id) {
        const int column = static_cast<int>(id) / rows, row = static_cast<int>(id) % rows;
        const Box box{column * column_width, row * height, column_width, height};
        const LineRead line = read_line(DiscFont::message, columns_of(page, box, 0), Damage::mended);
        if (line.unread == 0)
            messages.at(id) = text_by_gaps(line);
    }
    return messages;
}
} // namespace kf::text
