#include "desktop_dialog.h"

#include <kf/platform/disc_choice.h>
#include <kf/platform/language_choice.h>

#include <SDL3/SDL.h>

#include <array>
#include <cstdio>

namespace kf {
std::optional<std::string> ask_for_disc(const std::string &problem) {
    if (!problem.empty())
        std::fprintf(stderr, "kf2: %s\n", problem.c_str());
    const std::string text = problem.empty()
                                 ? "Choose your disc\n\nVerdite2 plays King's Field (SLUS-00158) from your own copy. "
                                   "Choose its disc image: a .cue, .bin, .iso or .chd."
                                 : problem + "\n\nChoose another disc image.";
    auto path = ask_for_image({text, "Choose disc...", "Quit"});
    if (!path)
        std::fprintf(stderr, "kf2: no disc was chosen: one can be named with --disc\n");
    return path;
}

std::optional<TextLanguage> ask_for_language() {
    constexpr std::array<const char *, 4> answers = {"English", "English, retranslated", "Japanese", "Quit"};
    const auto answer =
        ask_in_box("Choose the game's language\n\n"
                   "English is the US release's text.\n\n"
                   "Retranslated is a new English translation made from the Japanese release, for signs, dialogue, "
                   "descriptions, menus and names.\n\n"
                   "Japanese takes the text, menus and movies from your own Japanese disc, laid over the US disc.\n\n"
                   "You can change the language at any time in the settings.",
                   answers);
    if (!answer)
        return TextLanguage::english;
    switch (*answer) {
    case 0:
        return TextLanguage::english;
    case 1:
        return TextLanguage::retranslation;
    case 2:
        return TextLanguage::japanese;
    default:
        return std::nullopt;
    }
}

std::optional<std::string> ask_for_japanese_disc(const std::string &problem) {
    if (!problem.empty())
        std::fprintf(stderr, "kf2: %s\n", problem.c_str());
    const std::string text = "Choose your Japanese disc\n\n" +
                             (problem.empty() ? "Choose the disc image of the Japanese King's Field II (SLPS-00069 or "
                                                "SLPS-91003). You will choose the US disc next."
                                              : problem + "\n\nChoose another disc image.");
    return ask_for_image({text, "Choose disc...", "Back"});
}

void tell_start_problem(const std::string &problem) {
    std::fprintf(stderr, "kf2: %s\n", problem.c_str());
    if (!SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Verdite2", problem.c_str(), nullptr))
        std::fprintf(stderr, "kf2: no message box: %s\n", SDL_GetError());
}
} // namespace kf
