#ifndef KF_TEXT_FONT_FILES_H
#define KF_TEXT_FONT_FILES_H

// The port's three fonts, as files a player can edit: NAME.png holds the
// letters (kf/text/character_map.h), NAME.json where each one is,
// NAME_spacing.json the spacing, NAME_template.png an empty map to draw a new
// font in.

#include <kf/text/disc_fonts.h>
#include <kf/text/disc_text.h>
#include <kf/text/font.h>

#include <filesystem>
#include <optional>
#include <string>

namespace kf::text {
struct Fonts {
    Font dialogue; // dialogue and descriptions
    Font sign;     // signs and place cards
    Font menu;     // menus and the short messages in play: menu palette indices
};

// The fonts in folder. A font with no map there is written from the port's own
// first; one whose files cannot be read uses the port's own, and the log says so.
[[nodiscard]] Fonts load_fonts(const std::filesystem::path &folder, const Palette &menu_palette);
// Writes the port's own fonts over the folder's, a player's edits included. What
// went wrong, or nothing.
[[nodiscard]] std::optional<std::string> restore_fonts(const std::filesystem::path &folder);
// Writes maps of the disc's letters over the folder's; the spacing stays. What
// went wrong, or nothing.
[[nodiscard]] std::optional<std::string> write_disc_fonts(const std::filesystem::path &folder, const DiscFonts &fonts,
                                                          const Palette &menu_palette);
} // namespace kf::text

#endif // KF_TEXT_FONT_FILES_H
