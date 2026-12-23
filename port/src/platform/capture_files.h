#ifndef KF_PLATFORM_CAPTURE_FILES_H
#define KF_PLATFORM_CAPTURE_FILES_H

// Where the recordings a player makes go: captures/ in the user folder, each
// named by when it was made.

#include <filesystem>
#include <string>

namespace kf {
std::filesystem::path captures_folder(const std::string &user_folder);
std::string capture_time(); // now, local: "20261222-153012"
} // namespace kf

#endif // KF_PLATFORM_CAPTURE_FILES_H
