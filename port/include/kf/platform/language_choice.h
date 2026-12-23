#ifndef KF_PLATFORM_LANGUAGE_CHOICE_H
#define KF_PLATFORM_LANGUAGE_CHOICE_H

// The first start's question, before the disc is asked for: which language, and
// for Japanese which disc it is read from. main's launcher asks the same.

#include <kf/text/lettering.h>

#include <functional>
#include <optional>
#include <string>

namespace kf {
struct LanguageChooser {
    // Nothing when they would rather quit.
    std::function<std::optional<TextLanguage>()> ask_language;
    // Asks for the Japanese disc, saying what was wrong with the last one (""
    // the first time). Nothing to go back to the language.
    std::function<std::optional<std::string>(const std::string &problem)> ask_disc;
    // Why an image cannot be used as the Japanese disc, or nothing.
    std::function<std::optional<std::string>(const std::string &path)> check_disc;
};
struct ChosenLanguage {
    TextLanguage language = TextLanguage::english;
    std::string japanese_disc; // for Japanese, an image that was checked; else ""
};
// Asks until there is an answer that can be used, or they quit.
[[nodiscard]] std::optional<ChosenLanguage> choose_language(const LanguageChooser &chooser);

// LanguageChooser's questions with the desktop's own message box and file
// dialog. Before host_start; each starts SDL's video for itself. Where no box
// can be shown the language is English: the disc's question says what to do.
[[nodiscard]] std::optional<TextLanguage> ask_for_language();
[[nodiscard]] std::optional<std::string> ask_for_japanese_disc(const std::string &problem);
} // namespace kf

#endif // KF_PLATFORM_LANGUAGE_CHOICE_H
