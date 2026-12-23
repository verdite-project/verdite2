#ifndef KF_TEXT_JAPANESE_MENU_H
#define KF_TEXT_JAPANESE_MENU_H

// How the Japanese menu routine sets a label: a cell every 14 pixels and its
// accent over it. Latin letters are the US font's, closer together.

#include <kf/text/japanese_font.h>
#include <kf/text/japanese_script.h>
#include <kf/text/menu_text.h>

#include <vector>

namespace kf::text {
enum class LetterSource { us_font, japanese_font };
struct JapaneseMenuLetter {
    LetterSource source = LetterSource::japanese_font;
    int cell = 0;
    int x = 0; // from the line's x
};
// The Latin letters' font: the port's, or the disc's capitals where it is null.
struct LatinSetting {
    const Font *modern = nullptr;
    LetterSpacing spacing = LetterSpacing::fixed;
};
[[nodiscard]] std::vector<JapaneseMenuLetter> lay_japanese(const JapaneseCodes &codes, const LatinSetting &latin);
} // namespace kf::text

#endif // KF_TEXT_JAPANESE_MENU_H
