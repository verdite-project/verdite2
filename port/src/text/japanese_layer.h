#ifndef KF_TEXT_JAPANESE_LAYER_H
#define KF_TEXT_JAPANESE_LAYER_H

// Which sectors of the US disc the Japanese one replaces.

#include "../runtime/disc_layer.h"

#include <kf/platform/disc_image.h>
#include <kf/text/disc_text.h>

#include <optional>
#include <span>
#include <string>
#include <vector>

namespace kf::text {
// An entry ends with a checksum GAME refuses it without.
[[nodiscard]] bool has_good_checksum(std::span<const u8> entry);
void write_checksum(std::span<u8> entry);

// An archive's bytes with every picture of the Japanese one that differs in
// place of the US one's. Models that differ stay. Nothing when the two archives'
// tables differ.
[[nodiscard]] std::optional<std::vector<u8>> with_japanese_pictures(std::vector<u8> us_archive,
                                                                    std::span<const u8> japanese_archive);
// FDAT.T with the Japanese short messages, and nothing else changed.
[[nodiscard]] std::optional<std::vector<u8>> with_japanese_messages(std::vector<u8> us_archive,
                                                                    std::span<const u8> japanese_archive);
struct JapaneseLayer {
    psx::DiscLayer layer; // source not yet set
    std::vector<std::string> left_out;
};
[[nodiscard]] JapaneseLayer japanese_layer(const DiscImage &us, const DiscImage &japanese);
} // namespace kf::text

#endif // KF_TEXT_JAPANESE_LAYER_H
