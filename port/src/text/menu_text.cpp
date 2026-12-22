#include <kf/text/menu_text.h>

#include <algorithm>
#include <array>

namespace kf::text {
namespace {
struct CellRun {
    std::u16string_view characters;
    int first_cell;
};
constexpr std::array<CellRun, 6> cell_runs = {{
    {u"ABCDEFGHIJKLMNOPQRSTUVWXYZ", 0x00}, // the disc's
    {u"0123456789", 0x20},
    {u".,'-=/*#!■?", 0x30},
    {u"(", 0x40}, // the port's from here
    {u"abcdefghijklmnopqrstuvwxyz", 0x41},
    {u"):;&\"+%←→", 0x5B},
}};
constexpr int cell_rows = 7; // the rows of cells the runs fill

// The strip of digits and signs: two columns, a cell every 15 rows.
constexpr int strip_x = 240, strip_cells = 10, strip_column = 7, strip_letter_height = 14;
constexpr std::u16string_view strip_digits = u"0123456789", strip_signs = u"CEGLMPVXx/";

struct Extent {
    int x, y, width, height;
};
void copy_glyph(IndexedImage &image, const Font &font, char16_t letter, const Extent &to) {
    const Glyph *glyph = font.glyph(letter);
    if (!glyph)
        return;
    for (int y = 0; y < std::min(to.height, glyph->height); ++y)
        for (int x = 0; x < std::min(to.width, glyph->width); ++x)
            image.at(to.x + x, to.y + y) = glyph->at(x, y);
}

IndexedImage blank_image(int width, int height) {
    return {width, height, std::vector<u8>(static_cast<std::size_t>(width * height)), {}};
}

// ---- placing ----

// The digits' right edge in their column, which right-aligned labels share.
int digit_right(const Font &menu) {
    int right = 0;
    for (const char16_t digit : strip_digits)
        right = std::max(right, std::min(menu.left(digit) + menu.width(digit), menu_advance));
    return right > 0 ? right : menu_advance;
}

std::vector<MenuLetter> lay_in_columns(std::u16string_view label) {
    std::vector<MenuLetter> letters;
    for (std::size_t i = 0; i < std::min<std::size_t>(label.size(), menu_label_cells); ++i)
        if (const auto cell = menu_cell(label[i]); cell && *cell != menu_space_cell)
            letters.push_back({*cell, static_cast<int>(i) * menu_advance});
    return letters;
}
} // namespace

std::optional<u8> menu_cell(char16_t character) {
    if (character == u' ')
        return menu_space_cell;
    if (character == u'’')
        character = u'\'';
    for (const CellRun &run : cell_runs)
        if (const std::size_t at = run.characters.find(character); at != std::u16string_view::npos)
            return static_cast<u8>(run.first_cell + static_cast<int>(at));
    return std::nullopt;
}

std::optional<char16_t> menu_character(u8 cell) {
    if (cell == menu_space_cell)
        return u' ';
    for (const CellRun &run : cell_runs)
        if (cell >= run.first_cell && cell < run.first_cell + static_cast<int>(run.characters.size()))
            return run.characters[static_cast<std::size_t>(cell - run.first_cell)];
    return std::nullopt;
}

PagePatch menu_letters_patch(const Font &menu) {
    PagePatch patch{0, 0, blank_image(menu_cell_columns * menu_cell_width, cell_rows * menu_cell_height)};
    for (const CellRun &run : cell_runs)
        for (std::size_t i = 0; i < run.characters.size(); ++i) {
            const int cell = run.first_cell + static_cast<int>(i);
            copy_glyph(patch.image, menu, run.characters[i],
                       {(cell % menu_cell_columns) * menu_cell_width, (cell / menu_cell_columns) * menu_cell_height,
                        menu_cell_width, menu_cell_height});
        }
    return patch;
}

PagePatch menu_digits_patch(const Font &menu, const IndexedImage &disc_page) {
    constexpr int width = 16, height = strip_cells * menu_cell_height; // whole video memory words
    PagePatch patch{strip_x, 0, blank_image(width, height)};
    if (disc_page.width < strip_x + width || disc_page.height < height)
        return patch;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            patch.image.at(x, y) = disc_page.at(strip_x + x, y);
    for (int i = 0; i < strip_cells; ++i) {
        const auto at = static_cast<std::size_t>(i);
        const int y = i * menu_cell_height;
        copy_glyph(patch.image, menu, strip_digits[at], {0, y, strip_column, strip_letter_height});
        copy_glyph(patch.image, menu, strip_signs[at], {strip_column, y, strip_column, strip_letter_height});
    }
    return patch;
}

std::vector<MenuLetter> lay_label(const Font &menu, std::u16string_view label, LabelSpaces spaces,
                                  LetterSpacing spacing) {
    constexpr int slack = 3;            // pixels a label may run past the console's columns
    constexpr int condition_cells = 10; // the status page's Condition column
    if (spacing == LetterSpacing::fixed || label.size() < 2)
        return lay_in_columns(label);
    const std::size_t indent = label.find_first_not_of(u' ');
    if (indent == std::u16string_view::npos)
        return {};
    const std::u16string_view body = label.substr(indent);
    const PlacedLine placed = menu.place(body);
    const int first_ink = menu.left(body.front()); // the first letter stays where the console draws it
    const int width = placed.width + first_ink;
    if (width > (static_cast<int>(body.size()) * menu_advance) + slack)
        return lay_in_columns(label);

    const auto ending_in_cell = [&](int cells) { return ((cells - 1) * menu_advance) + digit_right(menu) - width; };
    int start = static_cast<int>(indent) * menu_advance;
    if (spaces == LabelSpaces::condition)
        start = ending_in_cell(condition_cells);
    else if (spaces == LabelSpaces::align_right && indent > 0)
        start = ending_in_cell(static_cast<int>(label.size()));

    std::vector<MenuLetter> letters;
    for (std::size_t i = 0; i < body.size(); ++i)
        if (const auto cell = menu_cell(body[i]); cell && *cell != menu_space_cell)
            letters.push_back({*cell, start + placed.ink_x[i] - menu.left(body[i]) + first_ink});
    return letters;
}
} // namespace kf::text
