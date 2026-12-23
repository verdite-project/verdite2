#ifndef KF_AUDIO_MIXER_H
#define KF_AUDIO_MIXER_H

// The mixer's own state, shared by its two files: sound.cpp runs it and
// sound_state.cpp saves it. Everyone else uses kf/audio/sound.h.
//
// Game thread.

#include <kf/audio/cd_input.h>
#include <kf/audio/codec.h>
#include <kf/audio/interpolation.h>
#include <kf/audio/note.h>
#include <kf/audio/reverb.h>
#include <kf/audio/sound.h>
#include <kf/audio/spatial_voice.h>
#include <kf/audio/wav_file.h>

#include <SDL3/SDL.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace kf {
inline constexpr unsigned voice_count = 24;
inline constexpr unsigned channel_count = 16;
inline constexpr s32 envelope_level_max = 32767;
inline constexpr u32 envelope_counter_period = 32768;
inline constexpr unsigned pitch_fraction_bits = 12;
// The block being played, after the samples the interpolation still needs of the last one.
inline constexpr std::size_t history_frames = interpolation_taps - 1;
inline constexpr std::size_t decoded_frames = history_frames + KF_AUDIO_ADPCM_BLOCK_FRAMES;

struct SoundBank {
    KfAudioBankData data;
    std::array<KfAudioSampleInfo, KF_AUDIO_SAMPLE_COUNT> samples;
    std::vector<u8> header, body; // as they were loaded
    unsigned references;
    SoundBank *next;
};
struct MusicChannel { u8 program, volume; };
struct MusicSequence {
    KfMusicInfo info;
    std::vector<KfMusicEvent> events;
    SoundBank *bank;
    MusicSequence *next;
    std::array<MusicChannel, channel_count> channels;
    std::size_t cursor;
    double frames_until_event;
    u32 tempo;
    int left, right; // 0 to 127, for the notes from now on
    unsigned plays_remaining;
    bool playing;
    bool paused;
};
enum class EnvelopePhase : u8 { Off, Attack, Decay, Sustain, Release };
struct Envelope {
    EnvelopePhase phase;
    s32 level;
    u32 counter;
};
struct Voice {
    SoundVoice id;
    SoundBank *bank;
    MusicSequence *sequence;
    const KfAudioTone *tone;
    Envelope envelope;
    KfAudioPredictor predictor;
    std::array<s16, decoded_frames> decoded;
    unsigned block_offset;
    u32 position; // in the decoded block, in pitch units
    u32 pitch;
    VolumeRegisters volume;
    u8 program, note, priority;
    std::uint64_t age;
    // Set while the voice is heard from a place; the scale takes its levels to the mix's.
    std::optional<SpatialVoice> spatial;
    float spatial_scale;
};
struct SoundState {
    SDL_AudioStream *stream;
    SoundBank *banks;
    MusicSequence *sequences;
    std::array<Voice, voice_count> voices;
    SoundVoice next_voice;
    std::uint64_t age;
    std::uint64_t rendered_frame;
    Reverb reverb;
    float reverb_left, reverb_right;
    Interpolation interpolation = SoundOptions{}.interpolation;
    float host_volume = SoundOptions{}.volume;
    float game_volume = 1, movie_volume = 1;
    float master_left, master_right;
    bool failed, paused;
    CdInput cd;
    float cd_left, cd_right;
    bool cd_mixed;
    // The mix and the reverb's return, for KF_CAPTURE_AUDIO.
    std::unique_ptr<WavFile> mix_capture, wet_capture;
};
extern SoundState sound;

// Stops everything and gives back every bank and sequence.
void mixer_clear();
// Queues the silence the output runs ahead by. False when the device failed.
bool mixer_queue_lead();
}

#endif // KF_AUDIO_MIXER_H
