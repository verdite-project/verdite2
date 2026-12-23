#ifndef KF_PLATFORM_CHD_SOURCE_H
#define KF_PLATFORM_CHD_SOURCE_H

// A .chd disc image: a compressed one, as MAME's chdman makes them.

#include <kf/platform/disc_image.h>

#include <filesystem>
#include <memory>
#include <string>
#include <variant>

namespace kf {
// The image's first track, or why it cannot be read, as a sentence for the player.
[[nodiscard]] std::variant<std::unique_ptr<SectorSource>, std::string> open_chd(const std::filesystem::path &path);
} // namespace kf

#endif // KF_PLATFORM_CHD_SOURCE_H
