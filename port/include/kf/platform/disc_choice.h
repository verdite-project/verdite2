#ifndef KF_PLATFORM_DISC_CHOICE_H
#define KF_PLATFORM_DISC_CHOICE_H

// Which disc image to play when none was named: the one the player chose last,
// else one they are asked for, until an image opens or they give up.

#include <functional>
#include <optional>
#include <string>

namespace kf {
struct DiscChooser {
    // Opens an image; why it cannot be used, or nothing.
    std::function<std::optional<std::string>(const std::string &path)> open;
    // Asks the player, saying what was wrong with the last one ("" the first
    // time). Nothing when they would rather quit.
    std::function<std::optional<std::string>(const std::string &problem)> ask;
};
struct ChosenDisc {
    std::string path; // open now
    bool asked;       // the player just chose it: worth remembering
};
// remembered is "" when no disc was chosen before.
std::optional<ChosenDisc> choose_disc(const std::string &remembered, const DiscChooser &chooser);

// DiscChooser::ask with the desktop's own message box and file dialog. Before
// host_start; starts SDL's video for itself.
std::optional<std::string> ask_for_disc(const std::string &problem);
// Tells the player why the game cannot start: on stderr, and in a message box
// where there is a desktop to show one.
void tell_start_problem(const std::string &problem);
} // namespace kf

#endif // KF_PLATFORM_DISC_CHOICE_H
