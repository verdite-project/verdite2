#ifndef KF_TEXT_PICTURE_TEXT_H
#define KF_TEXT_PICTURE_TEXT_H

// Signs, dialogue, descriptions and place cards: 256 x 256 pictures of text on
// the disc, lettered again from their words in the same palette.

#include <kf/text/font.h>
#include <kf/text/disc_text.h>

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kf::text {
inline constexpr int picture_size = 256;

enum class LetterSpacing { fixed, proportional };

// How a picture's text is set: dialogue from the left, a card centred with its
// lines balanced to even lengths.
enum class PictureStyle { dialogue, card };
// The archives, by the game's resource slots.
inline constexpr int talk_archive = 3, item_archive = 6;
[[nodiscard]] PictureStyle picture_style(int archive, int entry);

struct LineSetting {
    const Font &font;
    PictureStyle style;
    LetterSpacing spacing;
};
// The text's lines as a picture breaks them; '\n' always starts a new one.
[[nodiscard]] std::vector<std::u16string> picture_lines(std::u16string_view text, const LineSetting &setting);
// The picture with its text replaced: its size, palette and background stay.
[[nodiscard]] std::vector<u8> letter_picture(const IndexedImage &picture, std::u16string_view text,
                                             const LineSetting &setting);
} // namespace kf::text

#endif // KF_TEXT_PICTURE_TEXT_H
