// Unit tests for where the port keeps its files (port/include/kf/platform/user_folder.h).
#include <kf/platform/user_folder.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <random>

using namespace kf;
namespace fs = std::filesystem;

namespace {
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

struct Scratch {
    fs::path root = fs::temp_directory_path() / ("kf2-user-folder-" + std::to_string(std::random_device{}()));
    Scratch() { fs::create_directories(root / "install"); }
    ~Scratch() {
        std::error_code error;
        fs::remove_all(root, error);
    }
    Scratch(const Scratch &) = delete;
    Scratch &operator=(const Scratch &) = delete;
    std::string at(const char *name) const { return (root / name).string(); }
    std::string folder(const char *name) const { return (root / name / "").make_preferred().string(); }
};
} // namespace

int main() {
    const Scratch scratch;
    int profile_asked = 0;
    const auto profile = [&] {
        ++profile_asked;
        return scratch.at("profile");
    };

    UserFolder chosen = user_folder_from({"", {scratch.at("install")}}, profile);
    expect(chosen.path == scratch.folder("profile") && !chosen.portable, "no marker: the profile");
    expect(!chosen.problem && fs::is_directory(chosen.path), "the folder is made");

    std::ofstream(scratch.root / "install" / "portable.txt").close();
    profile_asked = 0;
    // An AppImage: its own tree first, then the folder the file is in.
    chosen = user_folder_from({"", {scratch.at("mount"), scratch.at("install")}}, profile);
    expect(chosen.path == scratch.folder("install/data") && chosen.portable, "a marker: data/ beside it");
    expect(profile_asked == 0, "portable: the profile is not touched");

    chosen = user_folder_from({scratch.at("named"), {scratch.at("install")}}, profile);
    expect(chosen.path == scratch.folder("named") && !chosen.portable, "VERDITE2_DATA outranks the marker");

    std::ofstream(scratch.root / "taken").close();
    chosen = user_folder_from({scratch.at("taken/inside"), {}}, profile);
    expect(chosen.problem.has_value(), "a folder that cannot be made is a problem");

    if (failures == 0)
        std::printf("user folder: all passed\n");
    return failures == 0 ? 0 : 1;
}
