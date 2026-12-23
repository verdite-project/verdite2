#include <kf/text/script.h>

#include <algorithm>
#include <utility>

namespace kf::text {
const PictureWords *picture_words(std::span<const PictureWords> pictures, int archive, int entry) {
    const auto key = std::pair(archive, entry);
    const auto at = std::ranges::lower_bound(
        pictures, key, {}, [](const PictureWords &picture) { return std::pair(picture.archive, picture.entry); });
    return at != pictures.end() && std::pair(at->archive, at->entry) == key ? &*at : nullptr;
}
} // namespace kf::text
