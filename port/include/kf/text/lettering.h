#ifndef KF_TEXT_LETTERING_H
#define KF_TEXT_LETTERING_H

// The game's text in the port's fonts: what the hooks in kf/text/text_hooks.h
// draw, by these options. Classic is the disc's own letters. Nothing here
// changes the game's data, so play is the same in every choice.

#include <filesystem>

namespace kf {
enum class TextFont { classic, modern };

struct TextOptions {
    TextFont font = TextFont::modern;
    // With the modern font:
    bool pictures = true;               // signs, dialogue and descriptions lettered again
    bool normal_case = true;            // menus and short messages in upper and lower case
    bool proportional_pictures = true;  // letters spaced by their shapes
    bool proportional_menus = true;
    bool shadow_pictures = false;       // a drop shadow a pixel down and right
    bool shadow_menus = false;
    bool operator==(const TextOptions &) const = default;
};

// The fonts' folder, where the player can edit them. Before the options.
void lettering_start(const std::filesystem::path &fonts_folder);
// Applied at once, the pages in video memory included.
void lettering_set_options(const TextOptions &options);
} // namespace kf

#endif // KF_TEXT_LETTERING_H
