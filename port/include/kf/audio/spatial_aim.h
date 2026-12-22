#ifndef KF_AUDIO_SPATIAL_AIM_H
#define KF_AUDIO_SPATIAL_AIM_H

// Where a sound in the world is heard from: the game's distance law and a
// direction, turned into what a SpatialVoice plays.

#include <kf/audio/spatial_voice.h>
#include <kf/platform/types.h>

namespace kf {
enum class PositionalMode : u8 {
    original,  // the game's: a pan set once, the same behind as in front
    speakers,  // the game's pan law kept current, behind told from front
    headphones // each ear's delay, shadow and level around a head
};

// In the game's world units (2048 a map cell), y growing downward.
struct WorldPosition {
    int x = 0, y = 0, z = 0;
};
struct Listener {
    WorldPosition position;
    int yaw = 0; // 4096 a turn
};
struct SoundSource {
    WorldPosition position;
    int volume = 0;             // 0 to 127
    int fade_distance = 0;      // where the sound reaches nothing
    bool on_other_layer = false; // the other half of a stacked map: half as loud
};

// The source's direction, as a unit vector's parts; close to the listener it
// turns to straight ahead.
struct SoundDirection {
    float left = 0;  // the side the game pans left
    float ahead = 1;
    float up = 0;
};
SoundDirection sound_direction(const SoundSource &source, const Listener &listener);
// The target for speakers or headphones (original has none and gets headphones').
SpatialTarget spatial_target(PositionalMode mode, const SoundSource &source, const Listener &listener);
}

#endif // KF_AUDIO_SPATIAL_AIM_H
