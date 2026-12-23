#ifndef KF_TEXT_JAPANESE_WORDS_H
#define KF_TEXT_JAPANESE_WORDS_H

// The port's own menu words in Japanese: the settings pages and the gear
// comparison, which the Japanese disc has no text for.

#include <optional>
#include <string>
#include <string_view>

namespace kf::text {
// A label in capitals in Japanese, a phrase at a time ("X1.5" and the like stay).
// Nothing when a word of it is not known.
[[nodiscard]] std::optional<std::u16string> japanese_words(std::u16string_view english);
} // namespace kf::text

#endif // KF_TEXT_JAPANESE_WORDS_H
