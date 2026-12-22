#include "mixer.h"

#include <kf/audio/positional.h>
#include <kf/audio/sound_state.h>
#include <kf/platform/host.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <span>
#include <utility>

namespace kf {
namespace {
// More than the library's 16 bank and 32 sequence handles can hold at once.
constexpr std::size_t most_banks = 64, most_sequences = 64;
constexpr std::size_t most_placed = 1024;
constexpr std::size_t most_events = std::size_t{1} << 20;
constexpr std::size_t most_header_bytes = std::size_t{1} << 17, most_body_bytes = std::size_t{1} << 26;

struct SavedSequence {
    KfMusicInfo info;
    std::array<MusicChannel, channel_count> channels;
    double frames_until_event;
    std::uint64_t cursor;
    s32 bank;
    u32 tempo, plays_remaining;
    s32 left, right;
    u8 playing, paused;
};
struct SavedVoice {
    std::uint64_t age;
    s32 bank, sequence, tone; // places; the tone in its program
    SoundVoice id;
    EnvelopePhase phase;
    u8 program, note, priority;
    s32 envelope_level;
    u32 envelope_counter;
    KfAudioPredictor predictor;
    std::array<s16, decoded_frames> decoded;
    u32 block_offset, position, pitch;
    VolumeRegisters volume;
};
struct SavedPlacedVoice {
    SoundVoice voice;
    WorldPosition position;
    s32 volume, fade_distance, on_other_layer, asked_volume;
};
struct SavedMixer {
    std::uint64_t age, rendered_frame;
    SoundVoice next_voice;
    float master_left, master_right, cd_left, cd_right, reverb_left, reverb_right;
    ReverbPreset room; // its echoes are not kept
    u8 cd_mixed;
};

template <typename T>
int place_in(const T *first, const T *wanted) {
    int place = 0;
    for (const T *one = first; one; one = one->next, ++place)
        if (one == wanted)
            return place;
    return no_sound_place;
}

SavedSequence saved_sequence(const MusicSequence &from) {
    SavedSequence saved{};
    saved.info = from.info;
    saved.channels = from.channels;
    saved.frames_until_event = from.frames_until_event;
    saved.cursor = from.cursor;
    saved.bank = sound_bank_place(from.bank);
    saved.tempo = from.tempo;
    saved.plays_remaining = from.plays_remaining;
    saved.left = from.left;
    saved.right = from.right;
    saved.playing = from.playing;
    saved.paused = from.paused;
    return saved;
}

SavedVoice saved_voice(const Voice &from) {
    SavedVoice saved{};
    if (from.envelope.phase == EnvelopePhase::Off) {
        saved.id = from.id;
        return saved; // silent: only its number can still be asked for
    }
    saved.age = from.age;
    saved.bank = sound_bank_place(from.bank);
    saved.sequence = sound_sequence_place(from.sequence);
    saved.tone = static_cast<s32>(from.tone - from.bank->data.programs[from.program].tones.data());
    saved.id = from.id;
    saved.phase = from.envelope.phase;
    saved.program = from.program;
    saved.note = from.note;
    saved.priority = from.priority;
    saved.envelope_level = from.envelope.level;
    saved.envelope_counter = from.envelope.counter;
    saved.predictor = from.predictor;
    saved.decoded = from.decoded;
    saved.block_offset = from.block_offset;
    saved.position = from.position;
    saved.pitch = from.pitch;
    saved.volume = from.volume;
    return saved;
}

// What put_back takes over, until then its own.
struct Loaded {
    std::vector<std::unique_ptr<SoundBank>> banks;
    std::vector<std::unique_ptr<MusicSequence>> sequences;
    std::array<Voice, voice_count> voices{};
    PlacedSounds placed;
    SavedMixer mixer{};
};

template <typename... Values>
bool finite(Values... values) {
    return (std::isfinite(values) && ...);
}

template <typename T>
bool is_place(int place, const std::vector<std::unique_ptr<T>> &list) {
    return place >= 0 && static_cast<std::size_t>(place) < list.size();
}

// The bank as SsVabTransBody would have loaded it, so checked by the same code.
std::unique_ptr<SoundBank> read_bank(verdite::ByteReader &in) {
    auto header = in.list<u8>(most_header_bytes), body = in.list<u8>(most_body_bytes);
    if (!header || !body)
        return nullptr;
    auto bank = std::make_unique<SoundBank>();
    if (kf_audio_bank_decode(*header, *body, bank->data) != KF_CODEC_OK)
        return nullptr;
    for (std::size_t i = 0; i < bank->data.sample_count; ++i) {
        const auto &range = bank->data.samples[i];
        if (kf_audio_sample_info(std::span(*body).subspan(range.offset, range.size), bank->samples[i]) != KF_CODEC_OK)
            return nullptr;
    }
    bank->header = std::move(*header);
    bank->body = std::move(*body);
    return bank;
}

bool playable(const KfMusicEvent &event) {
    if (event.channel >= channel_count || event.note > 127 || event.velocity > 127)
        return false;
    switch (event.kind) {
    case KfMusicEventKind::Volume:
    case KfMusicEventKind::Program: return event.value <= 127;
    case KfMusicEventKind::PitchBend: return event.value <= 0x3fff;
    case KfMusicEventKind::Tempo: return event.value != 0;
    case KfMusicEventKind::NoteOff:
    case KfMusicEventKind::NoteOn:
    case KfMusicEventKind::End: return true;
    }
    return false;
}

bool is_level(s32 value) { return value >= 0 && value <= 127; }

bool playable(const SavedSequence &saved, const std::vector<KfMusicEvent> &events) {
    const bool channels = std::ranges::all_of(
        saved.channels, [](const MusicChannel &channel) { return channel.program <= 127 && channel.volume <= 127; });
    // A stopped score rests just past its end.
    const bool cursor = saved.playing ? saved.cursor < events.size() : saved.cursor <= events.size();
    return channels && cursor && !events.empty() && events.back().kind == KfMusicEventKind::End &&
           std::ranges::all_of(events, [](const KfMusicEvent &event) { return playable(event); }) &&
           saved.info.resolution != 0 && saved.info.tempo != 0 &&
           finite(saved.frames_until_event) && is_level(saved.left) && is_level(saved.right);
}

std::unique_ptr<MusicSequence> read_sequence(verdite::ByteReader &in, Loaded &loaded) {
    const auto saved = in.value<SavedSequence>();
    auto events = in.list<KfMusicEvent>(most_events);
    if (!saved || !events || !is_place(saved->bank, loaded.banks) || !playable(*saved, *events))
        return nullptr;
    auto sequence = std::make_unique<MusicSequence>();
    sequence->info = saved->info;
    sequence->events = std::move(*events);
    sequence->bank = loaded.banks[static_cast<std::size_t>(saved->bank)].get();
    ++sequence->bank->references;
    sequence->channels = saved->channels;
    sequence->cursor = static_cast<std::size_t>(saved->cursor);
    sequence->frames_until_event = saved->frames_until_event;
    sequence->tempo = saved->tempo;
    sequence->left = saved->left;
    sequence->right = saved->right;
    sequence->plays_remaining = saved->plays_remaining;
    sequence->playing = saved->playing != 0;
    sequence->paused = saved->paused != 0;
    return sequence;
}

// Everything but which tone it plays.
bool playable(const SavedVoice &saved) {
    constexpr u32 block_end = u32{KF_AUDIO_ADPCM_BLOCK_FRAMES} << pitch_fraction_bits;
    const auto is_register = [](int value) { return value >= 0 && value <= 0x3fff; };
    const auto pcm16 = [](s32 value) { return value >= INT16_MIN && value <= INT16_MAX; };
    return saved.phase <= EnvelopePhase::Release && saved.program < KF_AUDIO_PROGRAM_COUNT && saved.note <= 127 &&
           saved.envelope_level >= 0 && saved.envelope_level <= envelope_level_max &&
           saved.envelope_counter < envelope_counter_period && pcm16(saved.predictor.previous) &&
           pcm16(saved.predictor.older) && saved.position < block_end && saved.pitch <= pitch_max &&
           is_register(saved.volume.left) && is_register(saved.volume.right);
}

// Its sample's next block is one the sample has, or its end.
bool within_sample(const SavedVoice &saved, const SoundBank &bank, const KfAudioTone &tone) {
    const u32 end = bank.samples[tone.sample_index].frames / KF_AUDIO_ADPCM_BLOCK_FRAMES * KF_AUDIO_ADPCM_BLOCK_BYTES;
    return saved.block_offset <= end && saved.block_offset % KF_AUDIO_ADPCM_BLOCK_BYTES == 0;
}

bool read_voice(verdite::ByteReader &in, const Loaded &loaded, Voice &voice) {
    const auto saved = in.value<SavedVoice>();
    if (!saved || !playable(*saved))
        return false;
    voice.id = saved->id;
    if (saved->phase == EnvelopePhase::Off)
        return true;
    if (!is_place(saved->bank, loaded.banks) ||
        (saved->sequence != no_sound_place && !is_place(saved->sequence, loaded.sequences)))
        return false;
    voice.bank = loaded.banks[static_cast<std::size_t>(saved->bank)].get();
    const KfAudioProgram &program = voice.bank->data.programs[saved->program];
    if (saved->tone < 0 || saved->tone >= program.tone_count)
        return false;
    voice.tone = &program.tones[static_cast<std::size_t>(saved->tone)];
    if (!within_sample(*saved, *voice.bank, *voice.tone))
        return false;
    if (saved->sequence != no_sound_place)
        voice.sequence = loaded.sequences[static_cast<std::size_t>(saved->sequence)].get();
    voice.envelope = {saved->phase, saved->envelope_level, saved->envelope_counter};
    voice.predictor = saved->predictor;
    voice.decoded = saved->decoded;
    voice.block_offset = saved->block_offset;
    voice.position = saved->position;
    voice.pitch = saved->pitch;
    voice.volume = saved->volume;
    voice.program = saved->program;
    voice.note = saved->note;
    voice.priority = saved->priority;
    voice.age = saved->age;
    return true;
}

// Any place and volume can be aimed at, so there is nothing to check.
std::optional<PlacedSounds> read_placed(verdite::ByteReader &in) {
    const auto listener = in.value<Listener>();
    const auto saved = in.list<SavedPlacedVoice>(most_placed);
    if (!listener || !saved)
        return std::nullopt;
    PlacedSounds placed{*listener, {}};
    for (const SavedPlacedVoice &one : *saved)
        placed.voices.push_back(
            {one.voice, {one.position, one.volume, one.fade_distance, one.on_other_layer != 0}, one.asked_volume});
    return placed;
}

template <typename T, typename Read>
bool read_list(verdite::ByteReader &in, std::size_t most, std::vector<std::unique_ptr<T>> &list, Read read) {
    const auto count = in.value<u32>();
    if (!count || *count > most)
        return false;
    for (u32 i = 0; i < *count; ++i) {
        auto one = read(in);
        if (!one)
            return false;
        list.push_back(std::move(one));
    }
    return true;
}

// Into the mixer's list, in the same order.
template <typename T>
T *chain(std::vector<std::unique_ptr<T>> &list) {
    T *next = nullptr;
    for (auto one = list.rbegin(); one != list.rend(); ++one) {
        (*one)->next = next;
        next = one->release();
    }
    list.clear();
    return next;
}

void put_back(Loaded &loaded) {
    if (!sound.stream)
        return;
    mixer_clear();
    sound.banks = chain(loaded.banks);
    sound.sequences = chain(loaded.sequences);
    sound.voices = loaded.voices;
    sound.next_voice = loaded.mixer.next_voice;
    sound.age = loaded.mixer.age;
    sound.rendered_frame = loaded.mixer.rendered_frame;
    sound.master_left = loaded.mixer.master_left;
    sound.master_right = loaded.mixer.master_right;
    sound.cd_left = loaded.mixer.cd_left;
    sound.cd_right = loaded.mixer.cd_right;
    sound.cd_mixed = loaded.mixer.cd_mixed != 0;
    sound.reverb.set_preset(loaded.mixer.room);
    sound.reverb.clear();
    sound.reverb_left = loaded.mixer.reverb_left;
    sound.reverb_right = loaded.mixer.reverb_right;
    sound.cd.clear();
    positional_put_back(loaded.placed);
    if (!mixer_queue_lead())
        host_fail("Cannot go on with audio playback");
}

template <typename T>
u32 length_of(const T *first) {
    u32 count = 0;
    for (const T *one = first; one; one = one->next)
        ++count;
    return count;
}
} // namespace

int sound_bank_place(const SoundBank *bank) { return bank ? place_in(sound.banks, bank) : no_sound_place; }
int sound_sequence_place(const MusicSequence *sequence) {
    return sequence ? place_in(sound.sequences, sequence) : no_sound_place;
}

void sound_state_write(verdite::ByteWriter &out) {
    out.value(length_of(sound.banks));
    for (const SoundBank *bank = sound.banks; bank; bank = bank->next) {
        u32 scores = 0;
        for (const MusicSequence *sequence = sound.sequences; sequence; sequence = sequence->next)
            scores += sequence->bank == bank;
        out.value(static_cast<u8>(bank->references > scores));
        out.list(std::span<const u8>(bank->header));
        out.list(std::span<const u8>(bank->body));
    }
    out.value(length_of(sound.sequences));
    for (const MusicSequence *sequence = sound.sequences; sequence; sequence = sequence->next) {
        out.value(saved_sequence(*sequence));
        out.list(std::span<const KfMusicEvent>(sequence->events));
    }
    for (const Voice &voice : sound.voices)
        out.value(saved_voice(voice));
    const PlacedSounds placed = positional_sounds();
    out.value(placed.listener);
    std::vector<SavedPlacedVoice> voices;
    voices.reserve(placed.voices.size());
    for (const PlacedVoice &one : placed.voices)
        voices.push_back({one.voice, one.source.position, one.source.volume, one.source.fade_distance,
                          one.source.on_other_layer, one.asked_volume});
    out.list(std::span<const SavedPlacedVoice>(voices));
    SavedMixer mixer{};
    mixer.age = sound.age;
    mixer.rendered_frame = sound.rendered_frame;
    mixer.next_voice = sound.next_voice;
    mixer.master_left = sound.master_left;
    mixer.master_right = sound.master_right;
    mixer.cd_left = sound.cd_left;
    mixer.cd_right = sound.cd_right;
    mixer.cd_mixed = sound.cd_mixed;
    mixer.room = sound.reverb.preset();
    mixer.reverb_left = sound.reverb_left;
    mixer.reverb_right = sound.reverb_right;
    out.value(mixer);
}

std::optional<SoundStateRead> sound_state_read(verdite::ByteReader &in) {
    const auto loaded = std::make_shared<Loaded>();
    SoundStateRead read;
    const auto owned_bank = [&read](verdite::ByteReader &from) {
        const auto owned = from.value<u8>();
        auto bank = owned ? read_bank(from) : nullptr;
        if (bank) {
            bank->references = *owned != 0;
            read.banks.push_back({bank.get(), *owned != 0});
        }
        return bank;
    };
    if (!read_list(in, most_banks, loaded->banks, owned_bank) ||
        !read_list(in, most_sequences, loaded->sequences,
                   [&loaded](verdite::ByteReader &from) { return read_sequence(from, *loaded); }))
        return std::nullopt;
    // One nobody holds would never be given back.
    if (std::ranges::any_of(loaded->banks, [](const auto &bank) { return bank->references == 0; }))
        return std::nullopt;
    for (Voice &voice : loaded->voices)
        if (!read_voice(in, *loaded, voice))
            return std::nullopt;
    auto placed = read_placed(in);
    const auto mixer = in.value<SavedMixer>();
    if (!placed || !mixer || mixer->room > ReverbPreset::hall ||
        !finite(mixer->master_left, mixer->master_right, mixer->cd_left, mixer->cd_right, mixer->reverb_left,
                mixer->reverb_right))
        return std::nullopt;
    loaded->placed = std::move(*placed);
    loaded->mixer = *mixer;
    for (const auto &sequence : loaded->sequences)
        read.sequences.push_back(sequence.get());
    read.put_back = [loaded] { put_back(*loaded); };
    return read;
}
} // namespace kf
