#ifndef KF_TEXT_DISC_FONTS_H
#define KF_TEXT_DISC_FONTS_H

// The game's own letters, cut from the player's US disc: for a player who would
// rather start a font from them than from the port's.

#include <kf/text/disc_text.h>
#include <kf/text/font.h>

#include <functional>
#include <optional>

namespace kf::text {
enum class PictureArchive { talk, item }; // COM\TALK.T and ITEM.T, as GAME's archives 3 and 6
// One of the disc's pictures of text; nothing when it cannot be read.
using PictureSource = std::function<std::optional<IndexedImage>(PictureArchive archive, int entry)>;

// The letters the disc has; the few it lacks are drawn (port/fonts/*_drawn.png).
struct DiscFonts {
    GlyphMap dialogue;
    GlyphMap sign;
    GlyphMap menu; // its lower case is dialogue's in the menu's colours
};
// Nothing when any letter is not where the US disc has it.
[[nodiscard]] std::optional<DiscFonts> cut_disc_fonts(const PictureSource &pictures, const IndexedImage &menu_page);
} // namespace kf::text

#endif // KF_TEXT_DISC_FONTS_H
