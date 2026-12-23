#ifndef KF_PLATFORM_UPDATE_CHECK_H
#define KF_PLATFORM_UPDATE_CHECK_H

// Asks GitHub whether there is a newer release, main's UpdateCheck. It only
// says so: nothing is downloaded. The question is asked on a thread of its own,
// at most once an hour; between, and while GitHub cannot be reached, the last
// answer stands (update.json in the user folder). A build from no release never
// asks. All of it is called on the game thread.

#include <kf/platform/update_news.h>

#include <optional>
#include <string>

namespace kf {
// Starts asking if interface.update_check is on. KF_UPDATE_CHECK=0 never asks;
// =force does whatever the setting, the hour and the build.
void update_check_start(const std::string &folder, const std::string &version);
// Gives up a question still open.
void update_check_stop();

// A newer release the player has not skipped, once it is known.
[[nodiscard]] std::optional<Release> update_check_news();
// Hears no more of it; a later release is announced again.
void update_check_skip(const Release &release);
} // namespace kf

#endif // KF_PLATFORM_UPDATE_CHECK_H
