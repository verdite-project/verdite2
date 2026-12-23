#ifndef KF_PLATFORM_DESKTOP_DIALOG_H
#define KF_PLATFORM_DESKTOP_DIALOG_H

// The desktop's own message box and file dialog, for what is asked before the
// game has a window. On the main thread; each starts SDL's video for itself.

#include <optional>
#include <span>
#include <string>

namespace kf {
// Asks with one button for each answer, the first being the one Return presses
// and the last the one Escape does. Which was pressed; closing the box is the
// last. Nothing, with a line on stderr, when no box could be shown.
[[nodiscard]] std::optional<std::size_t> ask_in_box(const std::string &question, std::span<const char *const> answers);

// The disc image the player picks: "" when they closed the dialog. Nothing, with
// a line on stderr, when no dialog could be shown.
[[nodiscard]] std::optional<std::string> pick_disc_image();

struct ImageQuestion {
    std::string text;
    const char *pick;  // the button that opens the file dialog
    const char *leave; // the one that gives up
};
// The question, then the file dialog; a dialog closed without a choice goes back
// to the question. Nothing when they leave, or nothing could be asked.
[[nodiscard]] std::optional<std::string> ask_for_image(const ImageQuestion &question);
} // namespace kf

#endif // KF_PLATFORM_DESKTOP_DIALOG_H
