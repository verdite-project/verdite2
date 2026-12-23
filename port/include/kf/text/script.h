#ifndef KF_TEXT_SCRIPT_H
#define KF_TEXT_SCRIPT_H

// The words of a translation, as its tables hold them. The release's own text
// is read from the player's disc instead (picture_reader.h).

#include <span>
#include <string_view>

namespace kf::text {
struct PictureWords {
    int archive; // talk_archive or item_archive
    int entry;
    std::u16string_view words;
};
struct LabelWords {
    std::u16string_view us; // the US release's, in capitals in its menus
    std::u16string_view words;
};
// The words of one picture; pictures are by archive, then entry. Null for one with none.
[[nodiscard]] const PictureWords *picture_words(std::span<const PictureWords> pictures, int archive, int entry);
} // namespace kf::text

#endif // KF_TEXT_SCRIPT_H
