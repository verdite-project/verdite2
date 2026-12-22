#include <kf/platform/user_folder.h>

#include <SDL3/SDL.h>

#include <cstdio>
#include <filesystem>
#include <memory>

namespace kf {
namespace {
struct SdlFree {
    void operator()(char *text) const { SDL_free(text); }
};

// The names are from before the port was called Verdite2; players' saves are there.
std::string profile_folder() {
    const std::unique_ptr<char, SdlFree> folder(SDL_GetPrefPath("KingsField2", "SLUS00158"));
    if (folder)
        return folder.get();
    std::fprintf(stderr, "kf2: no user folder (%s): using the current one\n", SDL_GetError());
    return ".";
}

std::string variable(const char *name) {
    const char *text = SDL_getenv(name);
    return text ? text : "";
}
} // namespace

UserFolder user_folder() {
    UserFolderPlaces places{variable("VERDITE2_DATA"), {}};
    if (const char *base = SDL_GetBasePath())
        places.start_folders.emplace_back(base);
    // An AppImage's own tree is read-only: the player's file is the .AppImage.
    if (const std::string image = variable("APPIMAGE"); !image.empty())
        places.start_folders.push_back(std::filesystem::path(image).parent_path().string());
    return user_folder_from(places, profile_folder);
}
} // namespace kf
