#include <kf/audio/sound.h>

#include <kf/audio/cd_input.h>
#include <kf/audio/codec.h>
#include <kf/audio/note.h>
#include <kf/audio/wav_file.h>
#include <kf/platform/host.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace kf {
constexpr unsigned sample_rate = mixer_rate_hz;
constexpr unsigned voice_count = 24;
constexpr unsigned channel_count = 16;
constexpr unsigned buffered_frames = 4096;
constexpr unsigned mixer_batch_frames = 256;
constexpr int midi_value_max = 127;
constexpr float midi_value_scale = 127.0f;
constexpr int pitch_bend_center = 64;
constexpr double microseconds_per_second = 1000000.0;
constexpr std::uint64_t nanoseconds_per_second = 1000000000;
constexpr unsigned envelope_infinite_shift = 31;
constexpr unsigned envelope_infinite_step = 3;
constexpr unsigned envelope_rate_shift_pivot = 11;
constexpr s32 envelope_rising_step_base = 7;
constexpr s32 envelope_falling_step_base = -8;
constexpr s32 envelope_exponential_attack_threshold = 0x6000;
constexpr unsigned envelope_fraction_bits = 15;
constexpr u32 envelope_counter_period = 32768;
constexpr s32 envelope_level_max = 32767;
constexpr float envelope_level_scale = 32768.0f;
constexpr float pcm16_scale = 32768.0f;
// A volume register counts in 16384ths.
constexpr float volume_register_scale = 16384.0f;
constexpr unsigned pitch_fraction_bits = 12;
constexpr u32 pitch_fraction_mask = (1u << pitch_fraction_bits) - 1;
constexpr unsigned phase_shift = 4; // from a pitch fraction to interpolation_phases
// The block being played, after the samples the interpolation still needs of the last one.
constexpr std::size_t history_frames = interpolation_taps - 1;
constexpr std::size_t decoded_frames = history_frames + KF_AUDIO_ADPCM_BLOCK_FRAMES;

struct SoundBank {
    KfAudioBankData data;
    std::array<KfAudioSampleInfo, KF_AUDIO_SAMPLE_COUNT> samples;
    std::vector<u8> body;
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
    float master_left, master_right;
    bool failed, paused;
    CdInput cd;
    float cd_left, cd_right;
    bool cd_mixed;
    // The mix and the reverb's return, for KF_CAPTURE_AUDIO.
    std::unique_ptr<WavFile> mix_capture, wet_capture;
};
static SoundState sound;

static float volume(s16 value) { return std::clamp<int>(value, 0, midi_value_max) / midi_value_scale; }
static void bank_unref(SoundBank *bank) {
    if (--bank->references != 0)
        return;
    auto **link = &sound.banks;
    while (*link && *link != bank)
        link = &(*link)->next;
    if (*link)
        *link = bank->next;
    delete bank;
}

static void release(Voice &voice) {
    if (voice.envelope.phase != EnvelopePhase::Off && voice.envelope.phase != EnvelopePhase::Release) {
        voice.envelope.phase = EnvelopePhase::Release;
        voice.envelope.counter = 0;
    }
}

static float envelope_frame(Voice &voice) {
    auto &state = voice.envelope;
    const auto &parameters = voice.tone->envelope;
    unsigned shift = 0, step_bits = 0;
    bool exponential = false, decreasing = false, infinite = false;
    switch (state.phase) {
    case EnvelopePhase::Off: return 0;
    case EnvelopePhase::Attack:
        shift = parameters.attack_shift;
        step_bits = parameters.attack_step;
        exponential = parameters.attack_exponential;
        infinite = shift == envelope_infinite_shift && step_bits == envelope_infinite_step;
        break;
    case EnvelopePhase::Decay:
        shift = parameters.decay_shift;
        exponential = decreasing = true;
        break;
    case EnvelopePhase::Sustain:
        shift = parameters.sustain_shift;
        step_bits = parameters.sustain_step;
        exponential = parameters.sustain_exponential;
        decreasing = parameters.sustain_decreasing;
        infinite = shift == envelope_infinite_shift && step_bits == envelope_infinite_step;
        break;
    case EnvelopePhase::Release:
        shift = parameters.release_shift;
        exponential = parameters.release_exponential;
        decreasing = true;
        infinite = shift == envelope_infinite_shift;
        break;
    }
    s32 step = decreasing ? envelope_falling_step_base + static_cast<s32>(step_bits) : envelope_rising_step_base - static_cast<s32>(step_bits);
    step *= 1 << (shift < envelope_rate_shift_pivot ? envelope_rate_shift_pivot - shift : 0);
    u32 increment = envelope_counter_period >> (shift > envelope_rate_shift_pivot ? shift - envelope_rate_shift_pivot : 0);
    if (exponential && !decreasing && state.level > envelope_exponential_attack_threshold) {
        if (shift < envelope_rate_shift_pivot - 1)
            step >>= 2;
        else if (shift >= envelope_rate_shift_pivot)
            increment >>= 2;
        else {
            step >>= 1;
            increment >>= 1;
        }
    } else if (exponential && decreasing) {
        step = (step * state.level) >> envelope_fraction_bits;
    }
    if (!infinite)
        increment = std::max(increment, 1u);
    state.counter += increment;
    if (state.counter >= envelope_counter_period) {
        state.counter &= envelope_counter_period - 1;
        state.level = std::clamp(state.level + step, 0, envelope_level_max);
        if (state.phase == EnvelopePhase::Attack && state.level == envelope_level_max) {
            state.phase = EnvelopePhase::Decay;
            state.counter = 0;
        } else if (state.phase == EnvelopePhase::Decay && state.level <= parameters.sustain_level) {
            state.phase = EnvelopePhase::Sustain;
            state.counter = 0;
        } else if (state.phase == EnvelopePhase::Release && state.level == 0) {
            state.phase = EnvelopePhase::Off;
        }
    }
    return state.level / envelope_level_scale;
}

// Decodes the voice's next block after the last one's end. False past the end
// of a sound that does not loop.
static bool decode_block(Voice &voice) {
    const auto index = voice.tone->sample_index;
    const auto &info = voice.bank->samples[index];
    const auto &range = voice.bank->data.samples[index];
    if (voice.block_offset == info.frames / KF_AUDIO_ADPCM_BLOCK_FRAMES * KF_AUDIO_ADPCM_BLOCK_BYTES) {
        if (!info.loop_end)
            return false;
        voice.block_offset = info.loop_begin / KF_AUDIO_ADPCM_BLOCK_FRAMES * KF_AUDIO_ADPCM_BLOCK_BYTES;
    }
    std::copy_n(voice.decoded.end() - history_frames, history_frames, voice.decoded.begin());
    // The validated, immutable block remains owned by the bank. Only the
    // voice's position jumps at a repeat; its two-sample history continues.
    if (kf_audio_decode_block({voice.bank->body.data() + range.offset + voice.block_offset, KF_AUDIO_ADPCM_BLOCK_BYTES},
                              voice.predictor, std::span(voice.decoded).subspan(history_frames)) != KF_CODEC_OK) {
        sound.failed = true;
        return false;
    }
    voice.block_offset += KF_AUDIO_ADPCM_BLOCK_BYTES;
    return true;
}

static Voice &voice_to_take() {
    Voice *chosen = &sound.voices.front();
    for (auto &voice : sound.voices) {
        if (voice.envelope.phase == EnvelopePhase::Off)
            return voice;
        if (voice.priority < chosen->priority
                || (voice.priority == chosen->priority && voice.age < chosen->age))
            chosen = &voice;
    }
    return *chosen;
}

static SoundVoice play_tone(SoundBank *bank, unsigned program, unsigned tone_index, unsigned note,
    const NoteLevel &level, MusicSequence *sequence = nullptr) {
    if (!bank || program >= KF_AUDIO_PROGRAM_COUNT || note > midi_value_max
            || tone_index >= bank->data.programs[program].tone_count)
        return no_sound_voice;
    const auto &program_data = bank->data.programs[program];
    const auto &tone = program_data.tones[tone_index];
    auto &voice = voice_to_take();
    voice = {};
    do { ++sound.next_voice; } while (!sound.next_voice);
    voice.id = sound.next_voice;
    voice.bank = bank;
    voice.sequence = sequence;
    voice.tone = &tone;
    voice.program = program;
    voice.note = note;
    voice.priority = std::max(tone.priority, program_data.priority);
    voice.age = ++sound.age;
    voice.envelope.phase = decode_block(voice) ? EnvelopePhase::Attack : EnvelopePhase::Off;
    voice.pitch = note_pitch(static_cast<int>(note), 0, tone);
    voice.volume = note_volume(level, bank->data.volume, program_data, tone);
    return voice.id;
}

static void play_note(SoundBank *bank, unsigned program, unsigned note, const NoteLevel &level,
    MusicSequence *sequence = nullptr) {
    if (!bank || program >= KF_AUDIO_PROGRAM_COUNT || note > midi_value_max)
        return;
    const auto &program_data = bank->data.programs[program];
    for (std::size_t i = 0; i < program_data.tone_count; ++i) {
        const auto &tone = program_data.tones[i];
        if (note >= tone.minimum_note && note <= tone.maximum_note)
            play_tone(bank, program, i, note, level, sequence);
    }
}

static double event_frames(const MusicSequence &sequence, u32 delta) {
    return static_cast<double>(delta) * sequence.tempo * sample_rate / (sequence.info.resolution * microseconds_per_second);
}

static void sequence_defaults(MusicSequence &sequence) {
    for (std::size_t i = 0; i < sequence.channels.size(); ++i)
        sequence.channels[i] = {static_cast<u8>(i), midi_value_max};
    sequence.tempo = sequence.info.tempo;
}

static void sequence_frame(MusicSequence &sequence) {
    if (!sequence.playing || sequence.paused)
        return;
    std::size_t processed = 0;
    while (sequence.frames_until_event <= 0) {
        if (++processed > sequence.events.size() + 1) {
            sound.failed = true;
            sequence.playing = false;
            return;
        }
        const auto &event = sequence.events[sequence.cursor++];
        auto &channel = sequence.channels[event.channel];
        switch (event.kind) {
        case KfMusicEventKind::NoteOff:
            for (auto &voice : sound.voices)
                if (voice.sequence == &sequence
                        && voice.program == channel.program && voice.note == event.note)
                    release(voice);
            break;
        case KfMusicEventKind::NoteOn:
            play_note(sequence.bank, channel.program, event.note,
                {.volume = event.velocity * channel.volume / midi_value_max,
                    .sequence_left = sequence.left, .sequence_right = sequence.right}, &sequence);
            break;
        case KfMusicEventKind::Volume: channel.volume = event.value; break;
        case KfMusicEventKind::Program: channel.program = event.value; break;
        case KfMusicEventKind::PitchBend:
            for (auto &voice : sound.voices)
                if (voice.sequence == &sequence && voice.program == channel.program)
                    voice.pitch = bent_pitch(voice.note, static_cast<int>(event.value >> 7) - pitch_bend_center, *voice.tone);
            break;
        case KfMusicEventKind::Tempo: sequence.tempo = event.value; break;
        case KfMusicEventKind::End:
            // A count of zero repeats indefinitely; otherwise stop after the last play.
            if (sequence.plays_remaining == 1) {
                sequence.playing = false;
                for (auto &voice : sound.voices)
                    if (voice.sequence == &sequence)
                        release(voice);
                return;
            }
            if (sequence.plays_remaining > 1)
                --sequence.plays_remaining;
            sequence.cursor = 0;
            break;
        }
        sequence.frames_until_event += event_frames(sequence, sequence.events[sequence.cursor].delta);
    }
    sequence.frames_until_event -= 1;
}

// The voice's next sample, and its position after it.
static float voice_sample(Voice &voice) {
    const u32 index = voice.position >> pitch_fraction_bits;
    const unsigned phase = (voice.position & pitch_fraction_mask) >> phase_shift;
    const auto window = std::span(voice.decoded).subspan(index).first<interpolation_taps>();
    const s32 source = interpolate(sound.interpolation, window, phase, voice.pitch);
    const float sample = static_cast<float>(source) / pcm16_scale * envelope_frame(voice);

    voice.position += voice.pitch;
    constexpr u32 block_end = u32{KF_AUDIO_ADPCM_BLOCK_FRAMES} << pitch_fraction_bits;
    if (voice.position >= block_end) {
        voice.position -= block_end;
        if (!decode_block(voice))
            voice.envelope.phase = EnvelopePhase::Off;
    }
    return sample;
}

static StereoFrame voice_frame(Voice &voice) {
    const float sample = voice_sample(voice);
    if (voice.spatial)
        return voice.spatial->process(sample * voice.spatial_scale);
    return {sample * static_cast<float>(voice.volume.left) / volume_register_scale,
        sample * static_cast<float>(voice.volume.right) / volume_register_scale};
}

struct MixedFrame {
    StereoFrame mix;
    StereoFrame wet; // the reverb's part of it, before the master volume
};

static MixedFrame mix_frame() {
    if (sound.paused || sound.failed)
        return {};
    for (auto *sequence = sound.sequences; sequence; sequence = sequence->next)
        sequence_frame(*sequence);
    StereoFrame dry, send;
    for (auto &voice : sound.voices) {
        if (voice.envelope.phase == EnvelopePhase::Off)
            continue;
        const StereoFrame out = voice_frame(voice);
        dry.left += out.left;
        dry.right += out.right;
        if (voice.tone->reverb) {
            send.left += out.left;
            send.right += out.right;
        }
    }
    const StereoFrame cd = sound.cd.next(sound.interpolation);
    if (sound.cd_mixed) {
        dry.left += cd.left * sound.cd_left;
        dry.right += cd.right * sound.cd_right;
    }
    StereoFrame wet = sound.reverb.process(send);
    wet = {wet.left * sound.reverb_left, wet.right * sound.reverb_right};
    return {{std::clamp((dry.left + wet.left) * sound.master_left, -1.0f, 1.0f),
        std::clamp((dry.right + wet.right) * sound.master_right, -1.0f, 1.0f)}, wet};
}

static std::uint64_t clock_frame() {
    const auto ns = host_clock_ns();
    return ns / nanoseconds_per_second * sample_rate + ns % nanoseconds_per_second * sample_rate / nanoseconds_per_second;
}

static void render_elapsed() {
    if (sound.paused || sound.failed)
        return;
    const auto target = clock_frame();
    const auto keep_from = target > buffered_frames ? target - buffered_frames : 0;
    const auto queued = SDL_GetAudioStreamQueued(sound.stream);
    if (queued < 0) {
        sound.failed = true;
        return;
    }
    // A stalled main thread must not leave playback permanently seconds behind.
    // Advance all elapsed state, but retain only recent samples after starvation.
    if (sound.rendered_frame < keep_from || queued > static_cast<int>(buffered_frames * 2 * sizeof(float) * 2)) {
        if (!SDL_ClearAudioStream(sound.stream)) {
            sound.failed = true;
            return;
        }
    }
    std::array<StereoFrame, mixer_batch_frames> frames, wet;
    while (sound.rendered_frame < target) {
        const unsigned count = std::min<std::uint64_t>(target - sound.rendered_frame, mixer_batch_frames);
        for (std::size_t i = 0; i < count; ++i) {
            const MixedFrame mixed = mix_frame();
            frames[i] = mixed.mix;
            wet[i] = mixed.wet;
        }
        if (sound.mix_capture)
            sound.mix_capture->write(std::span(frames).first(count));
        if (sound.wet_capture)
            sound.wet_capture->write(std::span(wet).first(count));
        const auto skip = sound.rendered_frame < keep_from
            ? std::min<std::uint64_t>(keep_from - sound.rendered_frame, count) : 0;
        const int bytes = (count - skip) * sizeof(StereoFrame);
        if (bytes && !SDL_PutAudioStreamData(sound.stream, frames.data() + skip, bytes)) {
            sound.failed = true;
            return;
        }
        sound.rendered_frame += count;
    }
}

static bool prime_stream() {
    // Device consumption trails the shared clock; never mix future game state.
    // Normal host waits service the stream at most eight milliseconds apart.
    static const std::array<float, buffered_frames * 2> silence{};
    sound.rendered_frame = clock_frame();
    return SDL_PutAudioStreamData(sound.stream, silence.data(), silence.size() * sizeof(float));
}

static void configure_reverb(ReverbPreset preset, s16 left, s16 right) {
    sound.reverb.set_preset(preset);
    sound.reverb_left = volume(left);
    sound.reverb_right = volume(right);
}

void sound_set_options(const SoundOptions &options) {
    sound_poll();
    sound.interpolation = options.interpolation;
    sound.reverb.set_mode(options.reverb);
    sound.host_volume = options.volume;
    if (sound.stream && !SDL_SetAudioStreamGain(sound.stream, sound.host_volume))
        std::fprintf(stderr, "Audio: %s\n", SDL_GetError());
}

void sound_cd_queue(std::span<const s16> samples, unsigned channels, unsigned rate_hz) {
    sound_poll();
    sound.cd.queue(samples, channels, rate_hz);
}

void sound_cd_volume(s16 left, s16 right) {
    sound_poll();
    sound.cd_left = volume(left);
    sound.cd_right = volume(right);
}

void sound_cd_mix(bool mixed) {
    sound_poll();
    sound.cd_mixed = mixed;
}

void sound_cd_clear() {
    sound_poll();
    sound.cd.clear();
}

static std::unique_ptr<WavFile> open_capture(const std::string &path) {
    auto file = std::make_unique<WavFile>(path);
    if (file->good())
        return file;
    std::fprintf(stderr, "Audio: cannot write %s\n", path.c_str());
    return nullptr;
}

// KF_CAPTURE_AUDIO=mix.wav writes the mix there, and the reverb's return
// beside it as mix-wet.wav.
static void start_capture() {
    const char *path = std::getenv("KF_CAPTURE_AUDIO");
    if (!path || !*path)
        return;
    std::filesystem::path wet = path;
    wet.replace_filename(wet.stem().string() + "-wet" + wet.extension().string());
    sound.mix_capture = open_capture(path);
    sound.wet_capture = open_capture(wet.string());
}

bool sound_start() {
    const SDL_AudioSpec spec{SDL_AUDIO_F32, 2, sample_rate};
    configure_reverb(ReverbPreset::studio_large, 0, 0);
    sound.master_left = sound.master_right = 1;
    sound.failed = sound.paused = false;
    start_capture();
    // The main thread renders elapsed samples before applying each command.
    // Device-sized demand callbacks can otherwise swallow a one-frame note gate.
    sound.stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!sound.stream || !SDL_SetAudioStreamGain(sound.stream, sound.host_volume) || !prime_stream() || !SDL_ResumeAudioStreamDevice(sound.stream)) {
        std::fprintf(stderr, "Audio: %s\n", SDL_GetError());
        if (sound.stream)
            SDL_DestroyAudioStream(sound.stream);
        sound.stream = nullptr;
        return false;
    }
    return true;
}

static void sequence_release(MusicSequence *sequence) {
    for (auto &voice : sound.voices)
        if (voice.sequence == sequence)
            voice = {};
    auto **link = &sound.sequences;
    while (*link && *link != sequence)
        link = &(*link)->next;
    if (*link)
        *link = sequence->next;
    bank_unref(sequence->bank);
    delete sequence;
}

static void clear() {
    sound.voices = {};
    while (sound.sequences)
        sequence_release(sound.sequences);
    while (sound.banks)
        bank_unref(sound.banks);
    SDL_ClearAudioStream(sound.stream);
}

void sound_shutdown() {
    if (!sound.stream)
        return;
    clear();
    sound.mix_capture.reset();
    sound.wet_capture.reset();
    SDL_DestroyAudioStream(sound.stream);
    sound.stream = nullptr;
}

void sound_poll() {
    if (!sound.stream)
        return;
    render_elapsed();
    if (sound.failed)
        host_fail("Audio playback failed");
}

void sound_set_paused(bool paused) {
    if (!sound.stream)
        return;
    sound_poll();
    sound.paused = paused;
    if (!(paused ? SDL_PauseAudioStreamDevice(sound.stream) : SDL_ResumeAudioStreamDevice(sound.stream)))
        host_fail("Cannot pause or resume audio playback");
}

void sound_reset(ReverbPreset preset, s16 depth_left, s16 depth_right) {
    sound_poll();
    clear();
    configure_reverb(preset, depth_left, depth_right);
    sound.master_left = sound.master_right = 1;
    if (!prime_stream())
        host_fail("Cannot initialize audio playback");
}

void sound_set_reverb(ReverbPreset preset, s16 depth_left, s16 depth_right) {
    sound_poll();
    configure_reverb(preset, depth_left, depth_right);
}

int sound_voice_index(SoundVoice id) {
    for (std::size_t i = 0; id && i < sound.voices.size(); ++i)
        if (sound.voices[i].id == id)
            return static_cast<int>(i);
    return -1;
}

bool sound_voice_index_active(int index) {
    sound_poll();
    return index >= 0 && static_cast<std::size_t>(index) < sound.voices.size() &&
           sound.voices[index].envelope.phase != EnvelopePhase::Off;
}

void sound_voice_index_release(int index) {
    sound_poll();
    if (index >= 0 && static_cast<std::size_t>(index) < sound.voices.size())
        release(sound.voices[index]);
}

void sound_master_volume(s16 left, s16 right) {
    sound_poll();
    sound.master_left = volume(left);
    sound.master_right = volume(right);
}

SoundBank *sound_bank_load(const u8 *header, std::size_t header_size, const u8 *body, std::size_t body_size) try {
    auto bank = std::make_unique<SoundBank>();
    if (kf_audio_bank_decode({header, header_size}, {body, body_size}, bank->data) != KF_CODEC_OK)
        return nullptr;
    for (std::size_t i = 0; i < bank->data.sample_count; ++i) {
        const auto &range = bank->data.samples[i];
        if (kf_audio_sample_info({body + range.offset, range.size}, bank->samples[i]) != KF_CODEC_OK)
            return nullptr;
    }
    if (body_size > bank->body.max_size())
        return nullptr;
    bank->body.assign(body, body + body_size);
    bank->references = 1;
    sound_poll();
    bank->next = sound.banks;
    sound.banks = bank.release();
    return sound.banks;
} catch (const std::bad_alloc &) {
    return nullptr;
}

void sound_bank_release(SoundBank *bank) {
    if (!bank)
        return;
    sound_poll();
    for (auto &voice : sound.voices)
        if (voice.bank == bank)
            voice = {};
    for (auto *sequence = sound.sequences; sequence; sequence = sequence->next)
        if (sequence->bank == bank)
            sequence->playing = false;
    bank_unref(bank);
}

SoundVoice sound_voice_play(SoundBank *bank, s16 program, s16 tone, s16 note, s16 left, s16 right) {
    sound_poll();
    const auto id = play_tone(bank, program, tone, note, note_level(left, right));
    return id;
}

static Voice *playing_voice(SoundVoice id) {
    const int index = sound_voice_index(id);
    if (index < 0 || sound.voices[index].envelope.phase == EnvelopePhase::Off)
        return nullptr;
    return &sound.voices[index];
}

bool sound_voice_place(SoundVoice id, const SpatialTarget &target, int asked_volume) {
    Voice *voice = playing_voice(id);
    if (!voice || asked_volume <= 0)
        return false;
    // What the bank made of the volumes asked for, so its own scaling is kept.
    voice->spatial_scale = static_cast<float>(voice->volume.left + voice->volume.right) /
        (static_cast<float>(asked_volume) * volume_register_scale);
    voice->spatial.emplace(target);
    return true;
}

bool sound_voice_aim(SoundVoice id, const SpatialTarget &target) {
    Voice *voice = playing_voice(id);
    if (!voice || !voice->spatial)
        return false;
    voice->spatial->aim(target);
    return true;
}

void sound_voice_unplace(SoundVoice id) {
    if (Voice *voice = playing_voice(id))
        voice->spatial.reset();
}

void sound_voice_release(SoundVoice id) {
    if (!id)
        return;
    sound_poll();
    for (auto &voice : sound.voices)
        if (voice.id == id)
            release(voice);
}

void sound_note_play(SoundBank *bank, s16 program, s16 note, s16 left, s16 right) {
    sound_poll();
    play_note(bank, program, note, note_level(left, right));
}

void sound_note_release(SoundBank *bank, s16 program, s16 note) {
    sound_poll();
    for (auto &voice : sound.voices)
        if (!voice.sequence && voice.bank == bank && voice.program == program && voice.note == note)
            release(voice);
}

MusicSequence *sound_sequence_load(const u8 *data, std::size_t size, SoundBank *bank) try {
    if (!bank)
        return nullptr;
    auto sequence = std::make_unique<MusicSequence>();
    if (kf_music_decode({data, size}, sequence->events, sequence->info) != KF_CODEC_OK)
        return nullptr;
    sequence->bank = bank;
    sequence->left = sequence->right = midi_value_max;
    sound_poll();
    ++bank->references;
    sequence->next = sound.sequences;
    sound.sequences = sequence.release();
    return sound.sequences;
} catch (const std::bad_alloc &) {
    return nullptr;
} catch (const std::length_error &) {
    return nullptr;
}

void sound_sequence_play(MusicSequence *sequence) {
    if (!sequence)
        return;
    sound_poll();
    for (auto &voice : sound.voices)
        if (voice.sequence == sequence)
            voice = {};
    sequence_defaults(*sequence);
    sequence->cursor = 0;
    sequence->frames_until_event = event_frames(*sequence, sequence->events[0].delta);
    sequence->plays_remaining = 0;
    sequence->paused = false;
    sequence->playing = true;
}

void sound_sequence_play_count(MusicSequence *sequence, unsigned count) {
    sound_sequence_play(sequence);
    if (sequence)
        sequence->plays_remaining = count;
}

void sound_sequence_stop(MusicSequence *sequence) {
    if (!sequence)
        return;
    sound_poll();
    sequence->playing = false;
    for (auto &voice : sound.voices)
        if (voice.sequence == sequence)
            release(voice);
}

void sound_sequence_pause(MusicSequence *sequence, bool paused) {
    if (!sequence)
        return;
    sound_poll();
    sequence->paused = paused;
    if (paused)
        for (auto &voice : sound.voices)
            if (voice.sequence == sequence)
                release(voice);
}

void sound_sequence_volume(MusicSequence *sequence, s16 left, s16 right) {
    if (!sequence)
        return;
    sound_poll();
    sequence->left = std::clamp<int>(left, 0, midi_value_max);
    sequence->right = std::clamp<int>(right, 0, midi_value_max);
}

void sound_sequence_release(MusicSequence *sequence) {
    if (!sequence)
        return;
    sound_poll();
    sequence_release(sequence);
}
}
