#ifndef KF_TEXT_LETTERING_H
#define KF_TEXT_LETTERING_H

// The game's text in the port's fonts: what the hooks in kf/text/text_hooks.h
// draw, by these options. Classic is the disc's own letters. Nothing here
// changes the game's data, so play is the same in every choice.

#include <filesystem>
#include <optional>
#include <string>

namespace kf {
enum class TextFont { classic, modern };
// The words: the disc's; the Retranslation's, which is always in the modern font;
// or the player's Japanese disc's (japanese_disc.h), read at the start only.
enum class TextLanguage { english, retranslation, japanese };

struct TextOptions {
    TextLanguage language = TextLanguage::english;
    std::string japanese_disc; // its path; empty to look beside the US disc
    TextFont font = TextFont::modern;
    // With the modern font:
    bool pictures = true;               // signs, dialogue and descriptions lettered again
    bool normal_case = true;            // menus and short messages in upper and lower case
    bool proportional_pictures = true;  // letters spaced by their shapes
    bool proportional_menus = true;
    bool shadow_pictures = false;       // a drop shadow a pixel down and right
    bool shadow_menus = false;
    // The Retranslation's parts:
    bool retranslated_pictures = true;
    bool retranslated_labels = true; // menus, names and short messages
    bool workbook_at_start = true;   // a translator's own words (workbook.h), when there is one
    bool operator==(const TextOptions &) const = default;
};
// Whether the text is in the modern font.
[[nodiscard]] inline bool modern_lettering(const TextOptions &options) {
    return options.font == TextFont::modern || options.language == TextLanguage::retranslation;
}

// The fonts' folder, where the player can edit them. Before the options.
void lettering_start(const std::filesystem::path &fonts_folder);
// Puts the port's own fonts back in the folder, over a player's edits, and in
// use. What went wrong, or nothing.
[[nodiscard]] std::optional<std::string> lettering_restore_fonts();
// The same with the game's own letters, cut from the disc.
[[nodiscard]] std::optional<std::string> lettering_rebuild_fonts();
// Reads the workbook in the retranslation folder beside the fonts' and uses its
// words at once. What came of it, as a sentence for the player; what the
// workbook has wrong is in notes.txt beside it.
[[nodiscard]] std::string lettering_import_workbook();
// Back to the Retranslation as it is built in.
void lettering_forget_workbook();
// Applied at once, the pages in video memory included.
void lettering_set_options(const TextOptions &options);
} // namespace kf

#endif // KF_TEXT_LETTERING_H
