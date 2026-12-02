#ifndef KF_AUDIO_XA_H
#define KF_AUDIO_XA_H

// The CD-ROM XA ADPCM sound interleaved with the movies' video sectors.

#include <kf/platform/types.h>

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace kf {
inline constexpr std::size_t xa_raw_sector_bytes = 2352;

// One sector's sound: 16-bit samples, interleaved left/right when stereo.
struct XaSectorSound {
    unsigned rate_hz;
    unsigned channels;
    std::vector<s16> samples;
};

// Decodes the XA ADPCM sectors of one stream. Follows the first file and
// channel it is given, as the drive does once its filter is set, and keeps
// the predictor history from sector to sector.
class XaDecoder {
public:
    // Decodes a raw 2352-byte sector. Returns nothing for a sector that is not
    // 4-bit XA audio of the followed channel.
    std::optional<XaSectorSound> decode(std::span<const u8, xa_raw_sector_bytes> sector);

private:
    struct History {
        s32 previous = 0;
        s32 older = 0;
    };
    std::optional<std::array<u8, 2>> followed_; // file, channel
    std::array<History, 2> history_{};
};
}

#endif // KF_AUDIO_XA_H
