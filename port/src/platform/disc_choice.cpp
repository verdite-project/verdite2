#include <kf/platform/disc_choice.h>

#include <utility>

namespace kf {
std::optional<ChosenDisc> choose_disc(const std::string &remembered, const DiscChooser &chooser) {
    std::string problem;
    if (!remembered.empty()) {
        const auto unusable = chooser.open(remembered);
        if (!unusable)
            return ChosenDisc{remembered, false};
        problem = *unusable;
    }
    while (auto path = chooser.ask(problem)) {
        const auto unusable = chooser.open(*path);
        if (!unusable)
            return ChosenDisc{std::move(*path), true};
        problem = *unusable;
    }
    return std::nullopt;
}
} // namespace kf
