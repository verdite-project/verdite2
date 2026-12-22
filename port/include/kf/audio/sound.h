#ifndef KF_AUDIO_SOUND_H
#define KF_AUDIO_SOUND_H

#include <kf/audio/sound_options.h>
#include <kf/platform/types.h>

#include <cstddef>
#include <span>

namespace kf {
struct SoundBank;
struct MusicSequence;
using SoundVoice = u32;
inline constexpr SoundVoice no_sound_voice = 0;

bool sound_start();
void sound_shutdown();
void sound_poll();
// Takes effect at once; before sound_start or after it.
void sound_set_options(const SoundOptions &options);
void sound_set_paused(bool paused);
void sound_reset(ReverbPreset preset, s16 depth_left, s16 depth_right);
// Changes the reverb without releasing banks, sequences or voices.
void sound_set_reverb(ReverbPreset preset, s16 depth_left, s16 depth_right);
void sound_master_volume(s16 left, s16 right);
SoundBank *sound_bank_load(const u8 *header, std::size_t header_size,
    const u8 *body, std::size_t body_size);
void sound_bank_release(SoundBank *bank);
SoundVoice sound_voice_play(SoundBank *bank, s16 program, s16 tone, s16 note, s16 left, s16 right);
void sound_voice_release(SoundVoice voice);
// Plays the voice from a direction (kf/audio/spatial_voice.h) in place of its two
// volumes. asked_volume is the left plus right it was keyed on with, which the
// target's levels stand in for. False when the voice is over, or nothing was asked.
bool sound_voice_place(SoundVoice voice, const SpatialTarget &target, int asked_volume);
// Moves a placed voice. False when it is over or was never placed.
bool sound_voice_aim(SoundVoice voice, const SpatialTarget &target);
// Hands the voice back to its volumes.
void sound_voice_unplace(SoundVoice voice);
// Hardware voice numbers, as the original key-on and key-status calls use them.
int sound_voice_index(SoundVoice voice);
bool sound_voice_index_active(int index);
void sound_voice_index_release(int index);
void sound_note_play(SoundBank *bank, s16 program, s16 note, s16 left, s16 right);
void sound_note_release(SoundBank *bank, s16 program, s16 note);
MusicSequence *sound_sequence_load(const u8 *data, std::size_t size, SoundBank *bank);
void sound_sequence_play(MusicSequence *sequence);
// Plays a score the given number of times; zero repeats it indefinitely.
void sound_sequence_play_count(MusicSequence *sequence, unsigned count);
void sound_sequence_stop(MusicSequence *sequence);
void sound_sequence_pause(MusicSequence *sequence, bool paused);
// Heard in the notes from now on, as the library has it.
void sound_sequence_volume(MusicSequence *sequence, s16 left, s16 right);
void sound_sequence_release(MusicSequence *sequence);

// The CD audio input, which carries the movies' XA sound. Samples are 16-bit,
// interleaved when stereo, and play after what is already queued, scaled by the
// master volume and the CD input volume.
void sound_cd_queue(std::span<const s16> samples, unsigned channels, unsigned rate_hz);
// The CD input volume and whether the CD input is mixed in (LIBSND's serial A).
void sound_cd_volume(s16 left, s16 right);
void sound_cd_mix(bool mixed);
// Drops the queued CD audio, as stopping the drive does.
void sound_cd_clear();
}

#endif // KF_AUDIO_SOUND_H
