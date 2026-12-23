#include <kf/text/japanese_menu.h>

#include <algorithm>
#include <string>

namespace kf::text {
namespace {
struct LatinRun {
    std::vector<MenuLetter> letters;
    int width = 0;
};
LatinRun lay_latin(std::u16string text, const LatinSetting &latin) {
    if (!latin.modern)
        std::ranges::transform(text, text.begin(), [](char16_t c) {
            return c >= u'a' && c <= u'z' ? static_cast<char16_t>(c - u'a' + u'A') : c;
        });
    const int columns_width = static_cast<int>(text.size()) * menu_advance;
    if (!latin.modern || latin.spacing == LetterSpacing::fixed) {
        LatinRun run{{}, columns_width};
        for (std::size_t i = 0; i < text.size(); ++i)
            if (const auto cell = menu_cell(text[i]); cell && *cell != menu_space_cell)
                run.letters.push_back({*cell, static_cast<int>(i) * menu_advance});
        return run;
    }
    return {lay_label(*latin.modern, text, LabelSpaces::indent, latin.spacing),
            latin.modern->place(text).width + latin.modern->left(text.front())};
}

void add_cell(std::vector<JapaneseMenuLetter> &letters, u16 code, int x) {
    const int cell = code & japanese_cell_mask;
    if (cell != blank_cell)
        letters.push_back({LetterSource::japanese_font, cell, x});
    if ((code & voiced_mark) != 0)
        letters.push_back({LetterSource::japanese_font, voiced_cell, x});
    if ((code & half_voiced_mark) != 0)
        letters.push_back({LetterSource::japanese_font, half_voiced_cell, x});
}
} // namespace

std::vector<JapaneseMenuLetter> lay_japanese(const JapaneseCodes &codes, const LatinSetting &latin) {
    constexpr int after_latin = 1; // pixels before the next cell
    std::vector<JapaneseMenuLetter> letters;
    int pen = 0;
    for (std::size_t i = 0; i < codes.size();) {
        std::u16string text;
        for (; i < codes.size(); ++i) {
            const auto character = latin_of(codes[i]);
            if (!character)
                break;
            text += *character;
        }
        if (text.empty()) {
            add_cell(letters, codes[i++], pen);
            pen += japanese_advance;
            continue;
        }
        const LatinRun run = lay_latin(std::move(text), latin);
        for (const MenuLetter &letter : run.letters)
            letters.push_back({LetterSource::us_font, letter.cell, pen + letter.x});
        pen += run.width + (i < codes.size() ? after_latin : 0);
    }
    // Blanks in front align a label right; it still ends where the console's would.
    const bool is_aligned_right = !codes.empty() && (codes.front() & japanese_cell_mask) == blank_cell;
    const int moved = is_aligned_right ? (static_cast<int>(codes.size()) * japanese_advance) - pen : 0;
    for (JapaneseMenuLetter &letter : letters)
        letter.x += moved;
    return letters;
}
} // namespace kf::text
