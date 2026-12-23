#ifndef KF_AUDIO_SOUND_OPTIONS_H
#define KF_AUDIO_SOUND_OPTIONS_H

// The player's sound settings ("sound.*" in settings.json). The defaults are main's.

#include <kf/audio/interpolation.h>
#include <kf/audio/reverb.h>
#include <kf/audio/spatial_aim.h>

namespace kf {
struct SoundOptions {
    // How music, effects and the movies' sound are resampled.
    Interpolation interpolation = Interpolation::sinc;
    ReverbMode reverb = ReverbMode::enhanced;
    // Where sound effects are heard from (kf/audio/positional.h).
    PositionalMode positional = PositionalMode::headphones;
    // Everything's level on the way to the device, 0 to 1; not in a capture.
    float volume = 1;
    bool muted = false; // the same, but it keeps the level
    // In the mix, and so in a capture:
    float game_volume = 1;  // effects and music, their reverb with them
    float movie_volume = 1; // the sound streamed off the disc
};
}

#endif // KF_AUDIO_SOUND_OPTIONS_H
