#include <kf/platform/language_choice.h>

#include <utility>

namespace kf {
std::optional<ChosenLanguage> choose_language(const LanguageChooser &chooser) {
    while (const auto language = chooser.ask_language()) {
        if (*language != TextLanguage::japanese)
            return ChosenLanguage{*language, ""};
        std::string problem;
        while (auto path = chooser.ask_disc(problem)) {
            const auto unusable = chooser.check_disc(*path);
            if (!unusable)
                return ChosenLanguage{*language, std::move(*path)};
            problem = *unusable;
        }
    }
    return std::nullopt;
}
} // namespace kf
