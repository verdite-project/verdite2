#ifndef KF_TEXT_DISC_LETTERS_H
#define KF_TEXT_DISC_LETTERS_H

// The letters of the fonts the disc's pictures of text are in, by a code of
// their shapes, for picture_reader.cpp.

#include <kf/platform/types.h>

#include <cstdint>
#include <span>

namespace kf::text {
enum class DiscFont { dialogue, sign, message };
struct DiscLetter {
    std::uint64_t shape; // shape_code of its columns
    char16_t letter;
    int bearing; // pixels from its cell's left to its ink; 0 in the message font, which has no cells
};
std::span<const DiscLetter> disc_letters(DiscFont font); // by shape
} // namespace kf::text

#endif // KF_TEXT_DISC_LETTERS_H
