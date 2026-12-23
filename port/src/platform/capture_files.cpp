#include "capture_files.h"

#include <SDL3/SDL_time.h>

#include <array>
#include <cstdio>

namespace kf {
std::filesystem::path captures_folder(const std::string &user_folder) {
    return std::filesystem::path(user_folder) / "captures";
}

std::string capture_time() {
    SDL_Time now = 0;
    SDL_DateTime at{};
    if (!SDL_GetCurrentTime(&now) || !SDL_TimeToDateTime(now, &at, true))
        return "undated";
    std::array<char, 40> text{};
    std::snprintf(text.data(), text.size(), "%04d%02d%02d-%02d%02d%02d", at.year, at.month, at.day, at.hour, at.minute,
                  at.second);
    return text.data();
}
} // namespace kf
