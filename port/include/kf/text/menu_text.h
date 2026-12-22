#ifndef KF_TEXT_MENU_TEXT_H
#define KF_TEXT_MENU_TEXT_H

// Menu labels in the port's menu font. The game's font page has capitals,
// digits and some marks; the port's adds lower case and more marks in the cells
// after them, so a label is still cells of one page drawn by the game's own
// primitives.

#include <kf/text/disc_text.h>
#include <kf/text/font.h>
#include <kf/text/picture_text.h>

#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace kf::text {
// The menu font's page in video memory.
inline constexpr int menu_page_x = 832, menu_page_y = 256;
inline constexpr int menu_cell_width = 8, menu_cell_height = 15, menu_cell_columns = 16;
inline constexpr int menu_advance = 7;     // the console's, letters and digits
inline constexpr int menu_label_cells = 24; // the most a label has
inline constexpr u8 menu_space_cell = 0x7F;

// The cell a character is drawn from, and the character of a cell.
[[nodiscard]] std::optional<u8> menu_cell(char16_t character);
[[nodiscard]] std::optional<char16_t> menu_character(u8 cell);

// The two parts of the page the port draws: the cells, and the strip of digits
// and signs numbers are drawn from (over the disc's own, which has more in it).
struct PagePatch {
    int x = 0, y = 0;  // in the page, x a multiple of 4
    IndexedImage image;
};
[[nodiscard]] PagePatch menu_letters_patch(const Font &menu);
[[nodiscard]] PagePatch menu_digits_patch(const Font &menu, const IndexedImage &disc_page);

// What a label's leading spaces mean.
enum class LabelSpaces {
    indent,      // keep the left edge they give
    align_right, // the label ends where its last cell's digit would
    condition,   // the status page's Condition: ends with the numbers above it
};
struct MenuLetter {
    u8 cell = 0;
    int x = 0; // from the label's x
};
// The label's letters, spaces left out. Text set proportionally would now and
// then run wider than the console's; it is then set in the console's columns.
[[nodiscard]] std::vector<MenuLetter> lay_label(const Font &menu, std::u16string_view label, LabelSpaces spaces,
                                                LetterSpacing spacing);
} // namespace kf::text

#endif // KF_TEXT_MENU_TEXT_H
