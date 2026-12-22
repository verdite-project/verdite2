#ifndef KF_PLATFORM_USER_FOLDER_H
#define KF_PLATFORM_USER_FOLDER_H

// The one folder everything the port writes goes in: the settings, the memory
// card, the bookmarks and the crash reports. The first of these that applies:
//
//   VERDITE2_DATA    the folder it names (a second install, a test)
//   portable.txt     beside what the player starts, the game or its .AppImage:
//                    data/ next to it, and nothing outside that folder. Only
//                    the file's name matters.
//   the profile      the platform's per-user data folder
//
// Decided once, at start; whoever needs the folder is given it.

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace kf {
struct UserFolder {
    std::string path; // ends with a separator, and exists unless problem says why not
    bool portable = false;
    std::optional<std::string> problem;
};

// Looks where this run was started from, and makes the folder.
UserFolder user_folder();

// The decision on its own, for the test. profile is called only when neither of
// the others applies, as asking SDL for the profile's folder also makes it.
struct UserFolderPlaces {
    std::string named;                    // VERDITE2_DATA; empty when unset
    std::vector<std::string> start_folders; // where portable.txt may be
};
UserFolder user_folder_from(const UserFolderPlaces &places, const std::function<std::string()> &profile);
} // namespace kf

#endif // KF_PLATFORM_USER_FOLDER_H
