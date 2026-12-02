#include <kf/audio/xa.h>

// The sector layout and the ADPCM filters follow the public CD-ROM XA
// description: a subheader at byte 16, then 18 sound groups of 128 bytes,
// each with 16 header bytes and 112 bytes of samples for 8 sound units.

namespace kf {
namespace {
constexpr std::size_t subheader_offset = 16;
constexpr std::size_t groups_offset = 24;
constexpr std::size_t groups_per_sector = 18;
constexpr std::size_t group_bytes = 128;
constexpr std::size_t group_header_bytes = 16;
constexpr std::size_t units_per_group = 8;
constexpr std::size_t samples_per_unit = 28;
// The unit parameters sit at header bytes 4 to 11.
constexpr std::size_t unit_parameter_offset = 4;

constexpr u8 submode_audio = 0x04;
constexpr u8 submode_form2 = 0x20;
constexpr u8 coding_stereo = 0x01;
constexpr u8 coding_half_rate = 0x04;
constexpr u8 coding_bits_mask = 0x30; // nonzero: 8-bit samples, not decoded

constexpr std::array<s32, 5> filter_previous = {0, 60, 115, 98, 122};
constexpr std::array<s32, 5> filter_older = {0, 0, -52, -55, -60};
}

std::optional<XaSectorSound> XaDecoder::decode(std::span<const u8, xa_raw_sector_bytes> sector) {
    const u8 file = sector[subheader_offset];
    const u8 channel = sector[subheader_offset + 1];
    const u8 submode = sector[subheader_offset + 2];
    const u8 coding = sector[subheader_offset + 3];
    if ((submode & (submode_audio | submode_form2)) != (submode_audio | submode_form2) || (coding & coding_bits_mask))
        return std::nullopt;
    const std::array<u8, 2> stream = {file, channel};
    if (!followed_)
        followed_ = stream;
    if (*followed_ != stream)
        return std::nullopt;

    XaSectorSound sound;
    sound.channels = (coding & coding_stereo) ? 2 : 1;
    sound.rate_hz = (coding & coding_half_rate) ? 18900 : 37800;
    sound.samples.reserve(groups_per_sector * units_per_group * samples_per_unit);
    for (std::size_t group = 0; group < groups_per_sector; ++group) {
        const auto bytes = sector.subspan(groups_offset + group * group_bytes, group_bytes);
        // Stereo units alternate left and right, so units come in pairs.
        for (std::size_t unit = 0; unit < units_per_group; unit += sound.channels) {
            for (std::size_t n = 0; n < samples_per_unit; ++n) {
                for (std::size_t side = 0; side < sound.channels; ++side) {
                    const std::size_t u = unit + side;
                    const u8 parameter = bytes[unit_parameter_offset + u];
                    const unsigned shift = parameter & 0x0f;
                    const unsigned filter = (parameter >> 4) & 0x03;
                    const u8 packed = bytes[group_header_bytes + n * 4 + u / 2];
                    const auto nibble = static_cast<s16>(static_cast<u16>((packed >> ((u & 1) * 4)) & 0x0f) << 12);
                    History &history = history_[side];
                    s32 sample = (shift <= 12 ? nibble >> shift : 0) +
                                 (history.previous * filter_previous[filter] + history.older * filter_older[filter] + 32) / 64;
                    sample = sample < -32768 ? -32768 : sample > 32767 ? 32767 : sample;
                    history.older = history.previous;
                    history.previous = sample;
                    sound.samples.push_back(static_cast<s16>(sample));
                }
            }
        }
    }
    return sound;
}
}
