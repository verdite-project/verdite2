#ifndef KF_TEXT_JAPANESE_FONT_H
#define KF_TEXT_JAPANESE_FONT_H

// The Japanese menu font: which code draws which character, and its letters in
// the free cells of the US font's page. The page is full in the Japanese game,
// and the port still draws English from it, so letters are copied in as they
// are first drawn.

#include <kf/text/disc_text.h>
#include <kf/text/japanese_script.h>

#include <optional>
#include <string_view>
#include <vector>

namespace kf::text {
// A code is a cell of the page, sixteen to a row, with an accent to draw over it;
// or, the port's own, a character drawn from the US font.
inline constexpr u16 japanese_cell_mask = 0x0FFF, voiced_mark = 0x1000, half_voiced_mark = 0x2000;
inline constexpr u16 latin_character = 0x8000; // the character is the low seven bits
inline constexpr int voiced_cell = 0x2E, half_voiced_cell = 0x2F, blank_cell = 0xFF;
inline constexpr int japanese_cells = 17 * 16;
inline constexpr int japanese_cell_size = 15, japanese_advance = 14;
// In the US page a letter has one more column, so its cell is whole words of
// video memory.
inline constexpr int letter_cell_width = 16;

// The codes that draw a text; nothing when the font lacks one of its characters.
// Latin letters, digits, marks and spaces are the US font's.
[[nodiscard]] std::optional<JapaneseCodes> japanese_codes(std::u16string_view text);
// The Latin character of a code: the port's own, or one of the disc's wide cells.
[[nodiscard]] std::optional<char16_t> latin_of(u16 code);

struct FontCell {
    int x = 0, y = 0; // in the US font's page
};
class JapaneseLetters {
public:
    // The US and the Japanese font pages, as the discs have them.
    JapaneseLetters(const IndexedImage &us_page, const IndexedImage &japanese_page);
    struct Drawn {
        FontCell at;
        bool written = false; // the cell was just given this letter: upload it
    };
    // Where a letter is, at this vertical blank. A cell drawn in the last few is
    // not reused while there is another, since a queued frame still reads it.
    [[nodiscard]] Drawn letter(int cell, long vblank);
    // A letter's pixels, for its cell: letter_cell_width by japanese_cell_size.
    [[nodiscard]] IndexedImage pixels(int cell) const;
    // The page in video memory was written over: no letter is there.
    void forget();
    [[nodiscard]] std::size_t cell_count() const { return cells_.size(); }

private:
    struct Cell {
        FontCell at;
        int letter = -1;
        long used_at = 0;
    };
    IndexedImage letters_; // the Japanese page in the US palette
    std::vector<Cell> cells_;
};
} // namespace kf::text

#endif // KF_TEXT_JAPANESE_FONT_H
