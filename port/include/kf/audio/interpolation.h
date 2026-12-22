#ifndef KF_AUDIO_INTERPOLATION_H
#define KF_AUDIO_INTERPOLATION_H

// The sound between two source samples: how a voice or a movie's sound
// recorded at one rate is played at another.

#include <kf/platform/types.h>

#include <cstddef>
#include <span>

namespace kf {
enum class Interpolation : u8 {
    gaussian, // the console's: soft, shuts the top of the band
    cubic,    // Catmull-Rom over the same four samples
    sinc      // eight samples, band-limited by the pitch
};

inline constexpr std::size_t interpolation_taps = 8;
inline constexpr unsigned interpolation_phases = 256;
// The newest samples, oldest first.
using InterpolationWindow = std::span<const s16, interpolation_taps>;

// The sound phase/256 of the way between two neighbours in the window: the
// newest four's middle pair, or for sinc the eight's. pitch is the step the
// source is read at (kf/audio/note.h's units), which sinc needs to leave out what
// would fold back.
s32 interpolate(Interpolation kind, InterpolationWindow window, unsigned phase, u32 pitch);
}

#endif // KF_AUDIO_INTERPOLATION_H
