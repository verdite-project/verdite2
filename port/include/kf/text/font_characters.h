#ifndef KF_TEXT_FONT_CHARACTERS_H
#define KF_TEXT_FONT_CHARACTERS_H

#include <string>
#include <string_view>

namespace kf::text {
// Every character the picture fonts have; the menu font has a button's box too.
#define KF_TEXT_LETTERS u"!\"#%&'()*+,-./0123456789:;=?ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz←→"
inline constexpr std::u16string_view picture_letters = KF_TEXT_LETTERS;
inline constexpr std::u16string_view menu_letters = KF_TEXT_LETTERS u"■";
#undef KF_TEXT_LETTERS

// UTF-8 to UTF-16, whose characters the fonts' are; a broken one ends it.
[[nodiscard]] std::u16string font_characters(std::string_view utf8);
} // namespace kf::text

#endif // KF_TEXT_FONT_CHARACTERS_H
