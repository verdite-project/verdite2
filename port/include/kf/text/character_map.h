#ifndef KF_TEXT_CHARACTER_MAP_H
#define KF_TEXT_CHARACTER_MAP_H

// A font's files as the player may have edited them: a picture with each
// letter in a green frame, and the spacing's JSON. Checked here.

#include <kf/text/disc_text.h>
#include <kf/text/font.h>

#include <optional>
#include <string_view>
#include <vector>

namespace kf::text {
struct RgbImage {
    int width = 0;
    int height = 0;
    std::vector<u8> pixels; // three bytes a pixel
};
struct MapFormat {
    std::u16string_view letters;           // in the frames' order: rows, then left to right
    const Palette *menu_palette = nullptr; // pixels are its nearest colours; null: grey ink
};
// The map's letters, an empty cell being a letter the font does not have. A
// frame may be made wider or taller than the cells were; when there is not one
// a letter, positions_json says where they are. Nothing when neither does.
[[nodiscard]] std::optional<GlyphMap> read_character_map(const RgbImage &image, std::string_view positions_json,
                                                         const MapFormat &format);
// blank with the letters painted in the cells positions_json lists, for
// read_character_map to read back. A letter bigger than its cell is cut off.
[[nodiscard]] RgbImage paint_character_map(RgbImage blank, std::string_view positions_json, const GlyphMap &glyphs,
                                           const Palette *menu_palette);
// defaults with what the text says over them; nothing when it is not JSON. A
// comma before a closing bracket is let through.
[[nodiscard]] std::optional<SpacingRules> read_spacing(std::string_view json, SpacingRules defaults);
} // namespace kf::text

#endif // KF_TEXT_CHARACTER_MAP_H
