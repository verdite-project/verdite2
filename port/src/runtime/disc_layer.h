#ifndef KF_RUNTIME_DISC_LAYER_H
#define KF_RUNTIME_DISC_LAYER_H

// Sectors read from somewhere else than the disc in the drive. The game's own
// addresses and file table stay the drive's.

#include <kf/platform/disc_image.h>

#include <array>
#include <optional>
#include <unordered_map>
#include <vector>

namespace kf::psx {
struct DiscLayer {
    // A run of sectors read from source: zeros past the source's own count.
    struct Range {
        u32 first = 0, count = 0;
        u32 source_first = 0, source_count = 0;
    };
    std::unordered_map<u32, std::array<u8, disc_data_bytes>> sectors; // the data of single ones, by address
    std::vector<Range> ranges;
    std::optional<DiscImage> source; // set when there are ranges
};
void disc_lay_over(DiscLayer layer);
// The disc in the drive as it is, without the layer; null before disc_open.
[[nodiscard]] const DiscImage *disc_in_drive();
} // namespace kf::psx

#endif // KF_RUNTIME_DISC_LAYER_H
