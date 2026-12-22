#ifndef KF_TEXT_FONT_H
#define KF_TEXT_FONT_H

// A pixel font and its spacing: each letter is drawn from its cell but placed
// by its ink. A letter starts at its first inked column and the next follows
// its last inked column plus a gap; a pair whose shapes leave room ("To") is
// then pulled closer, never so far that the two touch.

#include <kf/platform/types.h>

#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace kf::text {
// One byte a pixel, 0 clear: a grey in the picture fonts (full_ink and up is
// full), a palette index in the menu font.
struct Glyph {
    int width = 0;
    int height = 0;
    std::vector<u8> pixels;

    [[nodiscard]] u8 at(int x, int y) const {
        return pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) + static_cast<std::size_t>(x)];
    }
};
using GlyphMap = std::map<char16_t, Glyph>;
inline constexpr int full_ink = 232;

// What NAME_spacing.json holds, all in pixels.
struct SpacingRules {
    int gap = 1;      // between one letter's ink and the next
    int space = 4;    // a space's width
    int max_kern = 1; // how far a pair may be pulled together, 0 for not at all
    int line_gap = 0; // more between lines
    std::map<char16_t, int> advance; // a letter's whole advance, over its ink's
    std::map<char16_t, int> left;    // where a letter's ink starts, over its cell's
    std::map<char16_t, int> clear;   // the fewest clear pixels either side of a letter
    std::map<std::pair<char16_t, char16_t>, int> kern; // a pair's own kerning
};

struct PlacedLine {
    std::vector<int> ink_x; // where each character's ink starts, from the line's start
    int width = 0;          // to the end of the last letter's ink
};

class Font {
public:
    // cell_width and cell_height are the console's cells for this text.
    Font(int cell_width, int cell_height, GlyphMap glyphs, SpacingRules rules);

    // Null for a letter the font does not have.
    [[nodiscard]] const Glyph *glyph(char16_t letter) const;
    // Where the letter's ink starts in its cell, and the ink's width.
    [[nodiscard]] int left(char16_t letter) const;
    [[nodiscard]] int width(char16_t letter) const;
    // From this letter's ink to the next one's, before kerning.
    [[nodiscard]] int advance(char16_t letter) const;
    [[nodiscard]] int kern(char16_t first, char16_t second) const;
    [[nodiscard]] PlacedLine place(std::u16string_view line) const;

    [[nodiscard]] int cell_width() const { return cell_width_; }
    [[nodiscard]] int cell_height() const { return cell_height_; }
    [[nodiscard]] int line_gap() const { return rules_.line_gap; }
    [[nodiscard]] int tallest() const { return tallest_; } // the highest cell

private:
    struct Ink {
        int left = 0;
        int width = 0;
        std::vector<int> first, last; // each row's first and last inked column, -1 for none
    };
    static Ink ink_of(const Glyph &glyph);
    [[nodiscard]] int room_between(const Ink &first, const Ink &second) const;

    int cell_width_, cell_height_;
    int tallest_;
    GlyphMap glyphs_;
    std::map<char16_t, Ink> inks_;
    SpacingRules rules_;
};
} // namespace kf::text

#endif // KF_TEXT_FONT_H
