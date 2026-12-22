#ifndef KF_TEXT_PICTURE_READER_H
#define KF_TEXT_PICTURE_READER_H

// Reads the words in the disc's pictures of text, so they can be lettered again
// in another font. The port has none of the game's words itself: only a code
// for the shape of each letter (disc_letters.h). A letter with a pixel or two
// wrong, as some of the disc's are, is still read.

#include <kf/text/disc_text.h>
#include <kf/text/hud_text.h>

#include <array>
#include <optional>
#include <string>

namespace kf::text {
// A sign's, a line of dialogue's or a description's words, a '\n' between its
// lines. A letter the picture's right edge cuts off is left out. Nothing when a
// part of it is not letters of the disc's: another release's, or a drawing.
[[nodiscard]] std::optional<std::u16string> read_picture(const IndexedImage &picture);

// The short messages, in capitals as the disc has them, from their page; one
// that cannot be read is empty.
[[nodiscard]] std::array<std::u16string, hud_message_count> read_hud_page(const IndexedImage &page);
} // namespace kf::text

#endif // KF_TEXT_PICTURE_READER_H
