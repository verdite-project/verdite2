#include <kf/platform/user_folder.h>

#include <algorithm>
#include <filesystem>
#include <system_error>

namespace kf {
namespace {
namespace fs = std::filesystem;
constexpr const char *portable_marker = "portable.txt";
constexpr const char *portable_data = "data";

bool has_marker(const std::string &folder) {
    std::error_code error;
    return !folder.empty() && fs::is_regular_file(fs::path(folder) / portable_marker, error);
}

UserFolder made(const fs::path &folder, bool portable) {
    std::error_code error;
    const fs::path whole = fs::absolute(folder, error);
    // The empty name after it is the separator at the end.
    UserFolder made{((error ? folder : whole) / "").string(), portable, std::nullopt};
    fs::create_directories(made.path, error);
    if (error)
        made.problem = "Cannot make the folder " + made.path + ": " + error.message();
    return made;
}
} // namespace

UserFolder user_folder_from(const UserFolderPlaces &places, const std::function<std::string()> &profile) {
    if (!places.named.empty())
        return made(places.named, false);
    const auto portable = std::ranges::find_if(places.start_folders, has_marker);
    if (portable != places.start_folders.end())
        return made(fs::path(*portable) / portable_data, true);
    return made(profile(), false);
}
} // namespace kf
