#ifndef KF_TEXT_JAPANESE_DISC_H
#define KF_TEXT_JAPANESE_DISC_H

// The Japanese King's Field II laid over the US disc: its signs, dialogue,
// descriptions, short messages and movies, and what the menus, title and movies
// are read from. The US program and all it plays with stay. The disc is the
// player's own; nothing of it is kept on disk or in this program.

#include <kf/platform/disc_image.h>
#include <kf/text/disc_text.h>
#include <kf/text/japanese_script.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace kf {
// What the text and the movies need of the Japanese disc while the game runs.
struct JapaneseGame {
    std::optional<text::JapaneseScript> script;  // without it the menus stay English
    std::optional<text::IndexedImage> font_page;
    std::vector<u8> opening_songs, ending_song; // OP/OP.D and OP/ED.D (song_file.h); empty for none
};

// The first Japanese disc (SLPS-00069 or SLPS-91003): the player's choice, then
// each .cue and .chd in the US disc's folder and in its "Japanese discs" and
// "japanese" folders, by name.
[[nodiscard]] std::optional<DiscImage> find_japanese_disc(const std::filesystem::path &us_disc,
                                                          const std::filesystem::path &chosen);

// Why the image at path cannot be used as the Japanese disc, in the player's
// words, or nothing.
[[nodiscard]] std::optional<std::string> japanese_disc_problem(const std::filesystem::path &path);

// Lays it over the US disc in the drive, before the game starts. Without one the
// game is in English, with a line on stderr.
void japanese_start(const std::filesystem::path &us_disc, const std::filesystem::path &chosen);
// Null when this run is not Japanese.
[[nodiscard]] const JapaneseGame *japanese_game();
} // namespace kf

#endif // KF_TEXT_JAPANESE_DISC_H
