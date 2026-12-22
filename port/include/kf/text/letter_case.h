#ifndef KF_TEXT_LETTER_CASE_H
#define KF_TEXT_LETTER_CASE_H

// The game's menus and short messages, all in capitals, in upper and lower case
// as a book would set them.

#include <string>
#include <string_view>

namespace kf::text {
// A menu's label or a name: SWORD OF KINGS is Sword of Kings. The memory card's
// messages are sentences. Leading and trailing spaces stay, and the length.
[[nodiscard]] std::u16string label_in_normal_case(std::u16string_view capitals);
// A short message in play: A SOLDIER OF VERDITE is A soldier of Verdite.
[[nodiscard]] std::u16string message_in_normal_case(std::u16string_view capitals);
} // namespace kf::text

#endif // KF_TEXT_LETTER_CASE_H
