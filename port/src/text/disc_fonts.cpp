#include <kf/text/disc_fonts.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <string_view>

namespace kf::text {
namespace {
// Where a letter's cell is in the disc's pictures. Which pictures show each
// letter best was main's finding.
struct DiscPlace {
    char16_t letter;
    PictureArchive archive;
    int entry, x, y;
};
// A pixel to change in a letter once it is cut.
struct PixelEdit {
    char16_t letter;
    int x, y;
    u8 value;
};
using enum PictureArchive;

// clang-format off
constexpr std::array<DiscPlace, 65> dialogue_places = {{
    {u'!', talk, 17, 68, 108}, {u'"', talk, 15, 76, 108}, {u'\'', talk, 0, 28, 94}, {u'(', item, 370, 52, 129},
    {u')', item, 370, 140, 129}, {u',', talk, 0, 180, 94}, {u'-', talk, 4, 228, 108}, {u'.', talk, 0, 28, 150},
    {u'0', talk, 18, 124, 115}, {u'1', talk, 241, 68, 136}, {u'3', talk, 185, 76, 94}, {u'4', talk, 18, 116, 115},
    {u'5', talk, 422, 228, 136}, {u':', item, 375, 188, 115}, {u'?', talk, 0, 28, 108}, {u'A', talk, 1, 4, 101},
    {u'B', talk, 0, 196, 122}, {u'C', talk, 15, 84, 136}, {u'D', talk, 4, 132, 122}, {u'E', talk, 2, 4, 94},
    {u'F', talk, 9, 100, 80}, {u'G', talk, 1, 28, 115}, {u'H', talk, 4, 196, 108}, {u'I', talk, 3, 4, 115},
    {u'J', talk, 339, 180, 115}, {u'K', talk, 33, 4, 122}, {u'L', talk, 41, 204, 87}, {u'M', talk, 6, 4, 94},
    {u'N', talk, 9, 124, 150}, {u'O', talk, 64, 44, 101}, {u'P', talk, 39, 196, 122}, {u'Q', item, 265, 4, 94},
    {u'R', talk, 6, 100, 94}, {u'S', talk, 4, 4, 108}, {u'T', talk, 7, 4, 108}, {u'U', talk, 90, 180, 122},
    {u'V', talk, 7, 148, 108}, {u'W', talk, 4, 68, 122}, {u'Y', talk, 0, 4, 94}, {u'a', talk, 0, 92, 94},
    {u'b', talk, 1, 180, 129}, {u'c', talk, 0, 124, 108}, {u'd', talk, 0, 132, 94}, {u'e', talk, 0, 44, 94},
    {u'f', talk, 0, 188, 108}, {u'g', talk, 1, 172, 115}, {u'h', talk, 0, 148, 94}, {u'i', talk, 0, 196, 108},
    {u'j', talk, 13, 4, 143}, {u'k', talk, 1, 84, 115}, {u'l', talk, 0, 52, 122}, {u'm', talk, 0, 140, 108},
    {u'n', talk, 0, 60, 94}, {u'o', talk, 0, 12, 94}, {u'p', talk, 0, 36, 136}, {u'q', talk, 0, 12, 136},
    {u'r', talk, 0, 36, 94}, {u's', talk, 0, 28, 122}, {u't', talk, 0, 236, 94}, {u'u', talk, 0, 20, 94},
    {u'v', talk, 0, 100, 108}, {u'w', talk, 0, 76, 94}, {u'x', talk, 6, 132, 150}, {u'y', talk, 0, 4, 108},
    {u'z', talk, 150, 172, 122},
}};
constexpr std::array<DiscPlace, 60> sign_places = {{
    {u'!', item, 204, 152, 111}, {u'"', item, 181, 10, 94}, {u'\'', item, 163, 100, 118}, {u',', item, 166, 217, 128},
    {u'-', item, 188, 109, 128}, {u'.', item, 122, 64, 111}, {u'1', item, 133, 163, 120}, {u'2', item, 134, 163, 120},
    {u'3', item, 135, 163, 120}, {u'4', item, 136, 163, 120}, {u'5', item, 137, 163, 120},
    {u'6', item, 138, 163, 120}, {u'7', item, 140, 163, 120}, {u'A', item, 126, 136, 128},
    {u'B', item, 121, 127, 120}, {u'C', item, 124, 145, 119}, {u'D', item, 122, 100, 111}, {u'E', item, 141, 91, 111},
    {u'F', item, 123, 118, 120}, {u'G', item, 160, 127, 119}, {u'H', item, 130, 55, 120}, {u'I', item, 139, 190, 120},
    {u'K', item, 122, 190, 111}, {u'L', item, 127, 127, 120}, {u'M', item, 124, 37, 119}, {u'N', item, 121, 82, 120},
    {u'O', item, 188, 73, 111}, {u'P', item, 182, 19, 145}, {u'R', item, 123, 73, 120}, {u'S', item, 122, 28, 111},
    {u'T', item, 128, 118, 120}, {u'U', item, 214, 145, 128}, {u'V', item, 129, 127, 120}, {u'W', item, 163, 19, 102},
    {u'X', item, 204, 127, 128}, {u'Y', item, 200, 109, 128}, {u'a', item, 121, 109, 120},
    {u'b', item, 128, 136, 120}, {u'c', item, 122, 145, 111}, {u'd', item, 123, 100, 120}, {u'e', item, 122, 55, 111},
    {u'f', item, 124, 73, 119}, {u'g', item, 121, 145, 120}, {u'h', item, 124, 136, 136}, {u'i', item, 122, 136, 111},
    {u'k', item, 163, 181, 102}, {u'l', item, 121, 100, 120}, {u'm', item, 143, 163, 111}, {u'n', item, 123, 91, 120},
    {u'o', item, 121, 91, 120}, {u'p', item, 122, 118, 111}, {u'r', item, 123, 136, 120}, {u's', item, 122, 217, 111},
    {u't', item, 122, 163, 111}, {u'u', item, 122, 109, 111}, {u'v', item, 128, 82, 120}, {u'w', item, 131, 145, 111},
    {u'x', item, 164, 109, 145}, {u'y', item, 122, 208, 111}, {u'z', item, 184, 82, 137},
}};
constexpr std::array<PixelEdit, 15> dialogue_edits = {{
    {u',', 2, 9, 179}, {u',', 2, 10, 179}, {u',', 3, 11, 193}, {u',', 2, 12, 179}, {u';', 1, 2, 232}, {u';', 4, 2, 0},
    {u';', 1, 3, 232}, {u';', 2, 3, 179}, {u';', 3, 3, 179}, {u';', 4, 3, 0}, {u';', 1, 9, 179}, {u';', 2, 9, 179},
    {u';', 1, 10, 179}, {u';', 3, 11, 179}, {u';', 1, 12, 179},
}};
constexpr std::array<PixelEdit, 121> menu_edits = {{
    {u'a', 3, 4, 1}, {u'a', 1, 7, 1}, {u'a', 1, 8, 1}, {u'a', 6, 11, 1}, {u'b', 4, 4, 1}, {u'b', 6, 9, 1},
    {u'b', 1, 10, 1}, {u'b', 2, 10, 1}, {u'b', 1, 11, 1}, {u'c', 0, 6, 1}, {u'c', 0, 7, 1}, {u'c', 0, 8, 1},
    {u'c', 1, 9, 1}, {u'c', 1, 10, 1}, {u'd', 1, 5, 1}, {u'd', 1, 6, 1}, {u'd', 6, 6, 1}, {u'd', 1, 7, 1},
    {u'd', 5, 7, 1}, {u'd', 6, 7, 1}, {u'd', 1, 8, 1}, {u'd', 5, 8, 1}, {u'd', 1, 9, 1}, {u'd', 1, 10, 1},
    {u'd', 4, 10, 1}, {u'd', 3, 11, 1}, {u'd', 4, 11, 1}, {u'e', 1, 5, 1}, {u'e', 5, 5, 1}, {u'e', 1, 6, 1},
    {u'e', 5, 6, 1}, {u'e', 0, 7, 1}, {u'e', 1, 7, 1}, {u'e', 5, 7, 1}, {u'e', 0, 8, 1}, {u'e', 0, 9, 1},
    {u'e', 4, 10, 1}, {u'e', 4, 11, 1}, {u'f', 4, 4, 1}, {u'f', 4, 5, 1}, {u'g', 2, 7, 1}, {u'g', 3, 7, 1},
    {u'g', 1, 8, 1}, {u'h', 1, 5, 1}, {u'h', 2, 5, 1}, {u'h', 6, 11, 1}, {u'i', 3, 8, 1}, {u'i', 3, 9, 1},
    {u'i', 3, 10, 1}, {u'i', 3, 11, 1}, {u'j', 5, 10, 1}, {u'j', 5, 11, 1}, {u'j', 2, 12, 1}, {u'j', 3, 12, 1},
    {u'j', 4, 12, 1}, {u'k', 3, 6, 1}, {u'k', 4, 6, 1}, {u'l', 3, 5, 1}, {u'l', 2, 10, 1}, {u'l', 2, 11, 1},
    {u'm', 4, 6, 1}, {u'm', 1, 7, 1}, {u'm', 1, 8, 1}, {u'm', 3, 11, 1}, {u'm', 4, 11, 1}, {u'n', 2, 5, 1},
    {u'n', 1, 6, 1}, {u'n', 1, 7, 1}, {u'n', 1, 8, 1}, {u'n', 6, 8, 1}, {u'n', 6, 9, 1}, {u'n', 6, 10, 1},
    {u'n', 5, 11, 1}, {u'n', 6, 11, 1}, {u'o', 1, 5, 1}, {u'o', 1, 6, 1}, {u'o', 4, 10, 1}, {u'p', 5, 5, 1},
    {u'p', 5, 6, 1}, {u'p', 4, 10, 1}, {u'p', 0, 12, 1}, {u'p', 1, 12, 1}, {u'q', 4, 9, 1}, {u'r', 3, 5, 1},
    {u'r', 2, 9, 1}, {u'r', 1, 10, 1}, {u'r', 2, 10, 1}, {u's', 3, 8, 1}, {u't', 3, 6, 1}, {u't', 3, 7, 1},
    {u't', 3, 8, 1}, {u'u', 6, 6, 1}, {u'u', 5, 7, 1}, {u'u', 6, 7, 1}, {u'u', 0, 9, 1}, {u'u', 0, 10, 1},
    {u'u', 6, 11, 1}, {u'v', 5, 7, 1}, {u'v', 5, 8, 1}, {u'v', 4, 9, 1}, {u'v', 5, 9, 1}, {u'w', 7, 6, 1},
    {u'w', 4, 8, 1}, {u'w', 3, 9, 1}, {u'w', 4, 9, 1}, {u'w', 6, 11, 1}, {u'x', 6, 5, 1}, {u'x', 3, 8, 1},
    {u'x', 4, 8, 1}, {u'x', 2, 9, 1}, {u'y', 1, 6, 1}, {u'y', 1, 7, 1}, {u'y', 4, 10, 1}, {u'y', 3, 11, 1},
    {u'y', 2, 12, 1}, {u'z', 0, 4, 1}, {u'z', 2, 9, 1}, {u'z', 1, 10, 1}, {u'z', 4, 11, 1}, {u'z', 5, 11, 1},
    {u'z', 6, 11, 1},
}};
// clang-format on

struct CellSize {
    int width, height;
};
constexpr CellSize dialogue_cell{8, 14}, sign_cell{9, 18}, sign_arrow{18, 18}, menu_cell{8, 15};

// The commonest colour.
u8 background_of(const IndexedImage &picture) {
    std::array<std::size_t, 16> count{};
    for (const u8 pixel : picture.pixels)
        ++count[pixel & 15];
    return static_cast<u8>(std::ranges::max_element(count) - count.begin());
}

// The cell in greys, the picture's brightest colour being full ink.
Glyph cut_cell(const IndexedImage &picture, int left, int top, CellSize cell) {
    const u8 background = background_of(picture);
    double brightest = 0;
    for (const u8 pixel : picture.pixels)
        if (pixel != background)
            brightest = std::max(brightest, brightness_of(picture.palette[pixel & 15]));
    Glyph glyph{cell.width, cell.height, {}};
    for (int y = top; y < top + cell.height; ++y)
        for (int x = left; x < left + cell.width; ++x) {
            const bool inside = x >= 0 && y >= 0 && x < picture.width && y < picture.height;
            const u8 pixel = inside ? picture.at(x, y) : background;
            const double ink =
                pixel == background || brightest <= 0 ? 0 : brightness_of(picture.palette[pixel & 15]) / brightest;
            glyph.pixels.push_back(static_cast<u8>(std::lround(ink * full_ink)));
        }
    return glyph;
}

bool has_ink(const Glyph &glyph) {
    return std::ranges::any_of(glyph.pixels, [](u8 pixel) { return pixel != 0; });
}

// False when a letter is not there.
bool cut_letters(const PictureSource &pictures, std::span<const DiscPlace> places, CellSize cell, GlyphMap &into) {
    for (const DiscPlace &place : places) {
        const auto picture = pictures(place.archive, place.entry);
        if (!picture)
            return false;
        Glyph glyph = cut_cell(*picture, place.x, place.y, cell);
        if (!has_ink(glyph))
            return false;
        into.insert_or_assign(place.letter, std::move(glyph));
    }
    return true;
}

void apply_edits(std::span<const PixelEdit> edits, GlyphMap &glyphs) {
    for (const PixelEdit &edit : edits)
        if (const auto found = glyphs.find(edit.letter); found != glyphs.end()) {
            Glyph &glyph = found->second;
            glyph.pixels[(static_cast<std::size_t>(edit.y) * static_cast<std::size_t>(glyph.width)) +
                         static_cast<std::size_t>(edit.x)] = edit.value;
        }
}

// The nearest of the four greys the hand edits use.
u8 plain_grey(u8 grey) {
    if (grey < full_ink * 0.05)
        return 0;
    if (grey >= full_ink * 0.8)
        return full_ink;
    return grey >= full_ink * 0.55 ? 168 : 104;
}

// The disc has no semicolon: its comma under its colon, touched up.
void make_semicolon(GlyphMap &dialogue) {
    constexpr std::size_t upper_rows = 7;
    Glyph semicolon = dialogue.at(u',');
    const Glyph &colon = dialogue.at(u':');
    for (std::size_t i = 0; i < upper_rows * static_cast<std::size_t>(dialogue_cell.width); ++i)
        semicolon.pixels[i] = std::max(semicolon.pixels[i], colon.pixels[i]);
    dialogue.insert_or_assign(u';', std::move(semicolon));
    for (const char16_t letter : {u',', u';'})
        std::ranges::transform(dialogue.at(letter).pixels, dialogue.at(letter).pixels.begin(), plain_grey);
    apply_edits(dialogue_edits, dialogue);
}

// The menu page's cells are eight pixels apart, sixteen a row.
Glyph menu_letter(const IndexedImage &page, int cell) {
    const int left = cell % 16 * menu_cell.width, top = cell / 16 * menu_cell.height;
    Glyph glyph{menu_cell.width, menu_cell.height, {}};
    for (int y = top; y < top + menu_cell.height; ++y)
        for (int x = left; x < left + menu_cell.width; ++x)
            glyph.pixels.push_back(page.at(x, y));
    return glyph;
}

Glyph in_menu_colours(const Glyph &letter) {
    constexpr u8 full = 15, half = 12, faint = 2; // the menu palette's
    Glyph glyph{menu_cell.width, menu_cell.height, {}};
    for (const u8 grey : letter.pixels) {
        const double ink = static_cast<double>(grey) / full_ink;
        glyph.pixels.push_back(ink < 0.05 ? 0 : ink >= 0.85 ? full : ink >= 0.45 ? half : faint);
    }
    glyph.pixels.resize(static_cast<std::size_t>(menu_cell.width) * menu_cell.height);
    return glyph;
}

GlyphMap menu_letters(const IndexedImage &page, const GlyphMap &dialogue) {
    constexpr int first_digit = 0x20, first_mark = 0x30;
    constexpr std::u16string_view marks = u".,'-=/*#!■?";
    GlyphMap menu;
    for (int i = 0; i < 26; ++i)
        menu.insert_or_assign(static_cast<char16_t>(u'A' + i), menu_letter(page, i));
    for (int i = 0; i < 10; ++i)
        menu.insert_or_assign(static_cast<char16_t>(u'0' + i), menu_letter(page, first_digit + i));
    for (std::size_t i = 0; i < marks.size(); ++i)
        menu.insert_or_assign(marks[i], menu_letter(page, first_mark + static_cast<int>(i)));
    for (char16_t letter = u'a'; letter <= u'z'; ++letter)
        menu.insert_or_assign(letter, in_menu_colours(dialogue.at(letter)));
    apply_edits(menu_edits, menu);
    return menu;
}
} // namespace

std::optional<DiscFonts> cut_disc_fonts(const PictureSource &pictures, const IndexedImage &menu_page) {
    constexpr std::array<DiscPlace, 2> arrows = {{{u'→', item, 186, 118, 101}, {u'←', item, 190, 118, 101}}};
    if (menu_page.width < 16 * menu_cell.width || menu_page.height < 4 * menu_cell.height)
        return std::nullopt;
    DiscFonts fonts;
    if (!cut_letters(pictures, dialogue_places, dialogue_cell, fonts.dialogue) ||
        !cut_letters(pictures, sign_places, sign_cell, fonts.sign) ||
        !cut_letters(pictures, arrows, sign_arrow, fonts.sign))
        return std::nullopt;
    make_semicolon(fonts.dialogue);
    fonts.menu = menu_letters(menu_page, fonts.dialogue);
    return fonts;
}
} // namespace kf::text
