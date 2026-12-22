#ifndef KF_PLATFORM_BOOKMARKS_H
#define KF_PLATFORM_BOOKMARKS_H

// Remembered places of the debug tools: a position and a view, kept across
// runs in debug-bookmarks.json in the user folder. A bookmark names no region:
// brought back in another one, it is that place's coordinates there. No game or
// host calls, so it tests on its own.

#include <kf/platform/types.h>

#include <array>
#include <optional>
#include <string>

namespace kf {
struct Bookmark {
    s32 x, y, z;
    s32 pitch, yaw, roll; // the player's base angles, 4096 a turn
};
inline constexpr int bookmark_count = 4;
using Bookmarks = std::array<std::optional<Bookmark>, bookmark_count>;

std::string bookmarks_text(const Bookmarks &bookmarks);
// Slots the text does not hold whole and in range are empty.
Bookmarks bookmarks_parse(const std::string &text);
}

#endif // KF_PLATFORM_BOOKMARKS_H
