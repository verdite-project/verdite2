#ifndef KF_TEXT_SONG_FILE_H
#define KF_TEXT_SONG_FILE_H

// The movies' music as OP/OP.D and OP/ED.D hold it: pictures (OP.D's title), a
// VAB's header, its samples, then one SEQ after another.

#include <kf/platform/types.h>

#include <cstddef>
#include <optional>
#include <span>

namespace kf::text {
struct SongLayout {
    std::size_t bank_at = 0; // the VAB's header
    std::size_t samples_at = 0;
    std::size_t sequence_at = 0;
};
// The file's song by its number, from 0. Nothing when there is none, or a part
// before it runs past the file's end.
[[nodiscard]] std::optional<SongLayout> song_layout(std::span<const u8> file, int number);
} // namespace kf::text

#endif // KF_TEXT_SONG_FILE_H
