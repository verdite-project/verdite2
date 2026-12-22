#ifndef KF_AUDIO_POSITIONAL_H
#define KF_AUDIO_POSITIONAL_H

// Positional sound effects: a creature, a door or a spell is heard from where
// it is for as long as it plays, as the player walks and turns. GAME says where
// each sound is and where the player is (kf_hook_spatial_sound_begin,
// kf_hook_listener_moved in kf/platform/game_hooks.h); music, and sounds with
// no place, are left alone. Nothing here is read back by the game.

#include <kf/audio/sound.h>
#include <kf/audio/spatial_aim.h>

#include <vector>

namespace kf {
// original hands every voice back to the volumes the game gave it.
void positional_set_mode(PositionalMode mode);
// The sound library has keyed voice on, at these volumes: if it is the sound
// GAME is placing, the voice is aimed from here on.
void positional_voice_keyed(SoundVoice voice, int left, int right);

// What is placed, for a save state.
struct PlacedVoice {
    SoundVoice voice;
    SoundSource source;
    int asked_volume; // left and right together
};
struct PlacedSounds {
    Listener listener;
    std::vector<PlacedVoice> voices;
};
PlacedSounds positional_sounds();
// Once the mixer has these voices, playing; what was placed before is forgotten.
void positional_put_back(const PlacedSounds &sounds);
}

#endif // KF_AUDIO_POSITIONAL_H
