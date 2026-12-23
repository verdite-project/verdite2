#include <kf/platform/window_icon.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <memory>
#include <sstream>
#include <system_error>

namespace kf {
namespace {
constexpr std::array<int, 6> sizes_px = {16, 32, 48, 64, 128, 256};

struct SurfaceCloser {
    void operator()(SDL_Surface *surface) const { SDL_DestroySurface(surface); }
};
using Surface = std::unique_ptr<SDL_Surface, SurfaceCloser>;

Surface picture(const CardIcon &icon, int size_px) {
    const std::vector<u8> pixels = icon.enlarged(size_px / CardIcon::side_px);
    Surface surface(SDL_CreateSurface(size_px, size_px, SDL_PIXELFORMAT_RGBA32));
    if (!surface)
        return nullptr;
    const std::size_t row_bytes = static_cast<std::size_t>(size_px) * 4;
    for (std::size_t row = 0; row < static_cast<std::size_t>(size_px); ++row)
        std::memcpy(static_cast<u8 *>(surface->pixels) + row * static_cast<std::size_t>(surface->pitch),
                    pixels.data() + row * row_bytes, row_bytes);
    return surface;
}
} // namespace

void window_icon_show(SDL_Window *window, const CardIcon &icon) {
    const Surface smallest = picture(icon, sizes_px.front());
    bool made = smallest != nullptr;
    for (const int size_px : std::span(sizes_px).subspan(1)) {
        const Surface larger = made ? picture(icon, size_px) : nullptr;
        made = larger && SDL_AddSurfaceAlternateImage(smallest.get(), larger.get()); // which shares it
    }
    if (!made || !SDL_SetWindowIcon(window, smallest.get()))
        std::fprintf(stderr, "kf2: the window's icon: %s\n", SDL_GetError());
}

#ifdef __linux__
namespace {
namespace fs = std::filesystem;

fs::path data_home() {
    if (const char *named = std::getenv("XDG_DATA_HOME"); named && *named == '/')
        return named;
    const char *home = std::getenv("HOME");
    return home && *home ? fs::path(home) / ".local/share" : fs::path{};
}

// By its pixels: main writes the same picture as another file.
bool holds(const fs::path &path, const SDL_Surface &wanted) {
    std::error_code error;
    if (!fs::exists(path, error))
        return false;
    const Surface read(SDL_LoadPNG(path.c_str()));
    const Surface there(read ? SDL_ConvertSurface(read.get(), wanted.format) : nullptr);
    if (!there || there->w != wanted.w || there->h != wanted.h)
        return false;
    for (int row = 0; row < wanted.h; ++row)
        if (std::memcmp(static_cast<const u8 *>(there->pixels) + static_cast<std::ptrdiff_t>(row) * there->pitch,
                        static_cast<const u8 *>(wanted.pixels) + static_cast<std::ptrdiff_t>(row) * wanted.pitch,
                        static_cast<std::size_t>(wanted.w) * 4) != 0)
            return false;
    return true;
}

// Beside it first, then over it, so no reader sees half a file.
template <typename Write> bool replace_file(const fs::path &path, Write write) {
    const fs::path part = path.string() + ".part";
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    if (!error && write(part)) {
        fs::rename(part, path, error);
        if (!error)
            return true;
    }
    std::error_code ignored;
    fs::remove(part, ignored);
    std::fprintf(stderr, "kf2: the icon: %s was not written\n", path.c_str());
    return false;
}

bool entry_known(const fs::path &home) {
    const char *named = std::getenv("XDG_DATA_DIRS");
    std::istringstream folders(named && *named ? named : "/usr/local/share:/usr/share");
    std::error_code error;
    const fs::path entry = "applications/verdite2.desktop";
    if (fs::exists(home / entry, error))
        return true;
    for (std::string folder; std::getline(folders, folder, ':');)
        if (!folder.empty() && fs::exists(fs::path(folder) / entry, error))
            return true;
    return false;
}
} // namespace

std::future<void> desktop_icon_publish(const CardIcon &icon, const std::string &) {
    const fs::path home = data_home();
    if (home.empty())
        return {};
    for (const int size_px : sizes_px) {
        const std::string folder = std::format("{0}x{0}", size_px);
        const fs::path path = home / "icons/hicolor" / folder / "apps/verdite2.png";
        const Surface wanted = picture(icon, size_px);
        if (!wanted || holds(path, *wanted))
            continue;
        if (!replace_file(path, [&wanted](const fs::path &to) { return SDL_SavePNG(wanted.get(), to.c_str()); }))
            return {};
    }
    const char *image = std::getenv("APPIMAGE");
    if (!image || !*image || entry_known(home))
        return {};
    replace_file(home / "applications/verdite2.desktop", [image](const fs::path &to) {
        std::ofstream file(to, std::ios::binary);
        file << desktop_entry_text(image);
        file.close();
        return !file.fail();
    });
    return {};
}
#elif !defined(_WIN32) // whose half is shortcut_icon_windows.cpp
std::future<void> desktop_icon_publish(const CardIcon &, const std::string &) { return {}; }
#endif
} // namespace kf
