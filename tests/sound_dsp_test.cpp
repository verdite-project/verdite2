// Unit tests for the mixer's parts: a note's registers (kf/audio/note.h), interpolation,
// the reverbs, the CD input and the WAV file.
#include <kf/audio/cd_input.h>
#include <kf/audio/interpolation.h>
#include <kf/audio/note.h>
#include <kf/audio/reverb.h>
#include <kf/audio/wav_file.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iterator>
#include <memory>
#include <numbers>
#include <vector>

using namespace kf;

namespace {
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

constexpr double tau = 2 * std::numbers::pi;

double tone_at(double hz, std::size_t frame, double rate_hz = mixer_rate_hz) {
    return std::sin(tau * hz * static_cast<double>(frame) / rate_hz);
}

double decibels(double ratio) { return 20 * std::log10(std::max(ratio, 1e-9)); }

// The level of one frequency in the left side.
double level_at(const std::vector<StereoFrame> &frames, double hz) {
    double re = 0, im = 0;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        // A Hann window, so a loud neighbour does not leak in.
        const double window = 0.5 - 0.5 * std::cos(tau * static_cast<double>(i) / static_cast<double>(frames.size()));
        const double angle = tau * hz * static_cast<double>(i) / mixer_rate_hz;
        re += window * frames[i].left * std::cos(angle);
        im += window * frames[i].left * std::sin(angle);
    }
    return 4 * std::hypot(re, im) / static_cast<double>(frames.size());
}

double rms(const std::vector<StereoFrame> &frames) {
    double sum = 0;
    for (const StereoFrame &frame : frames)
        sum += frame.left * frame.left + frame.right * frame.right;
    return std::sqrt(sum / (2 * static_cast<double>(std::max<std::size_t>(frames.size(), 1))));
}

KfAudioTone tone_at_center(u8 center_note, u8 center_shift = 0) {
    KfAudioTone tone{};
    tone.center_note = center_note;
    tone.center_shift = center_shift;
    tone.volume = 127;
    tone.pan = 64;
    return tone;
}

void pitches_are_the_library_table() {
    // GAME.EXE's table begins 0x1000, 0x100e; its ninth and 33rd entries are 0x1078 and 0x11f5.
    expect(note_pitch(60, 0, tone_at_center(60)) == 0x1000, "the centre note plays as recorded");
    expect(note_pitch(60, 8, tone_at_center(60)) == 0x100e, "a sixteenth of a semitone");
    expect(note_pitch(60, 7, tone_at_center(60)) == 0x1000, "less than a sixteenth is dropped");
    expect(note_pitch(60, 0, tone_at_center(60, 64)) == 0x1078, "the tone's own shift");
    expect(note_pitch(62, 0, tone_at_center(60)) == 0x11f5, "two semitones up");
    expect(note_pitch(72, 0, tone_at_center(60)) == 0x2000 && note_pitch(48, 0, tone_at_center(60)) == 0x800,
           "an octave either way");
    expect(note_pitch(127, 0, tone_at_center(60)) == pitch_max, "no more than four times");
}

void bends_reach_the_tones_range() {
    KfAudioTone tone = tone_at_center(60);
    tone.bend_up = 2;
    tone.bend_down = 12;
    expect(bent_pitch(60, 0, tone) == 0x1000, "no bend");
    expect(bent_pitch(60, 63, tone) == 0x11f5, "all the way up is two semitones");
    const auto down = bent_pitch(60, -64, tone);
    expect(down > 0x7f0 && down < 0x800, "all the way down is an octave, less the library's last sixteenth");
}

void volumes_are_the_library_arithmetic() {
    KfAudioProgram program{};
    program.volume = 127;
    program.pan = 64;
    const KfAudioTone tone = tone_at_center(60);
    const VolumeRegisters full = note_volume({}, 127, program, tone);
    expect(full.right == 0x3fff, "everything at its most is full scale");
    expect(full.left == 14903, "a centred pan takes 63/64 off the left, three times over");
    const VolumeRegisters half = note_volume({.volume = 64}, 127, program, tone);
    expect(std::abs(half.right - 0x3fff / 4) < 80, "half the volume is a quarter of the level");

    const NoteLevel left = note_level(86, 41);
    expect(left.volume == 86 && left.pan == 41 * 64 / 86, "a sound to the left: the louder side, and a pan");
    const NoteLevel right = note_level(0, 100);
    expect(right.volume == 100 && right.pan == 127, "all the way right");
    expect(note_volume(right, 127, program, tone).left == 0, "which leaves the left silent");
    expect(note_level(500, -3).volume == 127, "volumes are held to 0 to 127");
}

void interpolation_passes_a_constant() {
    std::array<s16, interpolation_taps> flat;
    flat.fill(12000);
    for (unsigned phase = 0; phase < interpolation_phases; ++phase) {
        for (const u32 pitch : {0x800u, 0x1200u, 0x1800u, 0x4000u})
            expect(interpolate(Interpolation::sinc, flat, phase, pitch) == 12000, "sinc: a constant is unchanged");
        expect(interpolate(Interpolation::cubic, flat, phase, 0x1000) == 12000, "cubic: a constant is unchanged");
        expect(std::abs(interpolate(Interpolation::gaussian, flat, phase, 0x1000) - 12000) < 120,
               "gaussian: a constant within a hundredth");
    }
}

void interpolation_starts_on_a_sample() {
    const std::array<s16, interpolation_taps> window = {1, -20, 300, 4000, -5000, 600, -70, 8};
    expect(interpolate(Interpolation::sinc, window, 0, 0x1000) == 4000, "sinc: phase 0 is the source sample");
    expect(interpolate(Interpolation::cubic, window, 0, 0x1000) == 600, "cubic: phase 0 is the source sample");
    const std::array<s16, interpolation_taps> loud = {-32768, 32767, -32768, 32767, 32767, -32768, 32767, -32768};
    expect(interpolate(Interpolation::sinc, loud, 128, 0x1000) <= 32767, "an overshoot is clipped");
}

// A voice at half speed: what the interpolation leaves of the source's mirror image.
double image_level(Interpolation kind) {
    constexpr double source_hz = 6000; // of a 22050 Hz recording: its image is at 16050
    std::vector<s16> source(4096);
    for (std::size_t i = 0; i < source.size(); ++i)
        source[i] = static_cast<s16>(std::lrint(16000 * tone_at(source_hz, i, 22050)));
    std::vector<StereoFrame> out;
    for (std::size_t i = 0; i < (source.size() - interpolation_taps) * 2; ++i) {
        const auto window = std::span(source).subspan(i / 2).first<interpolation_taps>();
        out.push_back({static_cast<float>(interpolate(kind, window, i % 2 * 128, 0x800)) / 32768.0f, 0});
    }
    return decibels(level_at(out, 16050) / level_at(out, source_hz));
}

void sinc_leaves_the_least_image() {
    const double sinc = image_level(Interpolation::sinc), cubic = image_level(Interpolation::cubic);
    expect(sinc < cubic - 10, "sinc's image is well under cubic's");
    expect(sinc < -30, "and 30 dB under the sound");
}

template <typename Network> std::vector<StereoFrame> play(Network &network, double hz, std::size_t frames) {
    std::vector<StereoFrame> out;
    for (std::size_t i = 0; i < frames; ++i) {
        const auto sample = static_cast<float>(0.25 * tone_at(hz, i));
        out.push_back(network.process({sample, sample}));
    }
    return out;
}

void hardware_reverb_filters_what_legacy_folds() {
    const ReverbRoom &room = reverb_room(ReverbPreset::studio_large);
    HardwareReverb filtered(HardwareReverb::Resampling::half_band), held(HardwareReverb::Resampling::hold);
    filtered.set_room(room);
    held.set_room(room);
    // 15000 Hz folds down to 7050 in a network at 22050 Hz.
    expect(level_at(play(filtered, 15000, 44100), 7050) < 0.01 * level_at(play(held, 15000, 44100), 7050),
           "a treble send: 40 dB less folds into the tail");
    filtered.set_room(room);
    held.set_room(room);
    // A 4000 Hz tail is mirrored to 18050 by holding each sample.
    const auto clean = play(filtered, 4000, 44100), imaged = play(held, 4000, 44100);
    expect(decibels(level_at(clean, 18050) / level_at(clean, 4000)) < -60, "the filtered return has no image");
    expect(decibels(level_at(imaged, 18050) / level_at(imaged, 4000)) > -20, "the held one does");
    expect(std::abs(decibels(level_at(clean, 4000) / level_at(imaged, 4000))) < 1, "at the same level");
}

void a_cleared_reverb_has_no_tail() {
    for (const ReverbMode mode : {ReverbMode::hardware, ReverbMode::enhanced, ReverbMode::legacy}) {
        Reverb reverb;
        reverb.set_mode(mode);
        reverb.set_preset(ReverbPreset::hall);
        const auto loudest = [&reverb](float send) {
            float most = 0;
            for (int frame = 0; frame < 22050; ++frame) {
                const StereoFrame out = reverb.process({send, send});
                most = std::max({most, std::abs(out.left), std::abs(out.right)});
            }
            return most;
        };
        loudest(0.5f);
        expect(loudest(0) > 0.001f, "a tail rings on");
        loudest(0.5f);
        reverb.clear();
        expect(loudest(0) == 0, "cleared: silence");
        expect(reverb.preset() == ReverbPreset::hall, "in the same room");
        expect(loudest(0.5f) > 0.001f, "and it echoes again");
    }
}

void tanks_are_sized_from_the_room() {
    const auto studio = EnhancedReverb::tank_for(reverb_room(ReverbPreset::studio_large));
    // The mean of the room's two loops: (0xdfb - 0xb59 + 0x8d9 - 0x31d) / 2 words of 8 frames.
    expect(studio.line_frames.back() == 8568, "studio: the longest line is the room's loop");
    expect(std::ranges::is_sorted(studio.line_frames), "each line longer than the last");
    expect(std::ranges::all_of(studio.line_gains, [](float gain) { return gain > 0.4f && gain < 1; }),
           "every line decays");
    const auto hall = EnhancedReverb::tank_for(reverb_room(ReverbPreset::hall));
    expect(hall.line_frames.back() <= 11025 && hall.line_frames.back() > studio.line_frames.back(),
           "the hall is larger, up to a quarter second");
}

void enhanced_reverb_rings_and_dies() {
    const auto network = std::make_unique<EnhancedReverb>();
    expect(network->process({1, 1}).left == 0, "no room: silent");
    network->set_room(reverb_room(ReverbPreset::studio_large));
    std::vector<StereoFrame> tail;
    tail.reserve(std::size_t{6} * mixer_rate_hz);
    for (std::size_t i = 0; i < 6 * mixer_rate_hz; ++i)
        tail.push_back(network->process(i < 100 ? StereoFrame{0.5f, 0.5f} : StereoFrame{}));
    const auto second = [&](std::size_t from) {
        return std::vector(tail.begin() + static_cast<std::ptrdiff_t>(from * mixer_rate_hz),
                           tail.begin() + static_cast<std::ptrdiff_t>((from + 1) * mixer_rate_hz));
    };
    expect(rms(second(0)) > 1e-4, "a click rings");
    // The room's decay is 3.75 s for 60 dB: 16 dB a second at the longest, more where damped.
    const double lost = decibels(rms(second(1)) / rms(second(3)));
    expect(lost > 25 && lost < 60, "and dies at the room's rate");

    network->set_room(reverb_room(ReverbPreset::hall));
    for (std::size_t i = 0; i < 1200; ++i)
        network->process({});
    expect(network->process({}).left == 0, "a new room starts from silence");
}

void reverb_changes_mode_without_an_old_tail() {
    const auto reverb = std::make_unique<Reverb>();
    play(*reverb, 440, 44100);
    for (const ReverbMode mode : {ReverbMode::hardware, ReverbMode::legacy, ReverbMode::enhanced}) {
        reverb->set_mode(mode);
        std::vector<StereoFrame> quiet;
        quiet.reserve(44100);
        for (std::size_t i = 0; i < 44100; ++i)
            quiet.push_back(reverb->process({}));
        expect(rms(quiet) == 0, "a mode starts from silence");
        expect(rms(play(*reverb, 440, 44100)) > 0.001, "and answers a send");
    }
}

void cd_input_plays_at_its_own_rate() {
    CdInput cd;
    std::vector<s16> tone(2 * 8192);
    for (std::size_t i = 0; i < 8192; ++i)
        tone[i * 2] = static_cast<s16>(std::lrint(8000 * tone_at(1000, i, 37800)));
    cd.queue(std::span(tone).first(2 * 1023), 2, 37800);
    expect(!cd.playing(), "it waits for 1024 frames");
    cd.clear();
    cd.queue(tone, 2, 37800);
    expect(cd.playing(), "then plays");
    std::vector<StereoFrame> out;
    out.reserve(8820);
    for (std::size_t i = 0; i < 8820; ++i)
        out.push_back(cd.next(Interpolation::sinc));
    expect(std::abs(level_at(out, 1000) - 8000 / 32768.0) < 0.01, "1000 Hz comes out as 1000 Hz, as loud");
    expect(std::ranges::all_of(out, [](StereoFrame f) { return f.right == 0; }), "the sides stay apart");
    for (std::size_t i = 0; i < 44100; ++i)
        (void)cd.next(Interpolation::gaussian);
    expect(!cd.playing() && cd.next(Interpolation::sinc).left == 0, "a dry queue fades and stops");

    const std::vector<s16> mono(200000, 500);
    cd.queue(mono, 1, 18900);
    (void)cd.next(Interpolation::cubic);
    for (int i = 0; i < 64; ++i)
        (void)cd.next(Interpolation::cubic);
    const StereoFrame both = cd.next(Interpolation::cubic);
    expect(both.left == both.right && both.left > 0.015f, "mono plays on both sides, past a full queue");
}

void wav_files_read_back() {
    const auto path = std::filesystem::temp_directory_path() / "verdite2_sound_dsp_test.wav";
    {
        WavFile wav(path.string());
        expect(wav.good(), "a file opens");
        const std::array<StereoFrame, 3> frames = {{{0, 1}, {-2, 0.5f}, {0, 0}}};
        wav.write(frames);
    }
    std::ifstream file(path, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(file), {}};
    expect(bytes.size() == 44 + 3 * 4, "a header and three frames");
    if (bytes.size() == 56) {
        expect(bytes[40] == 12 && bytes[4] == 48, "with their sizes");
        const auto u16_at = [&](std::size_t at) {
            return static_cast<unsigned>(static_cast<u8>(bytes[at]) | static_cast<u8>(bytes[at + 1]) << 8);
        };
        expect(u16_at(46) == 0x7fff && u16_at(48) == 0x8001, "full scale, clipped past it");
    }
    file.close();
    std::filesystem::remove(path);
    expect(!WavFile("/nonexistent/sound.wav").good(), "a folder that is not there is reported");
}
} // namespace

int main() {
    pitches_are_the_library_table();
    bends_reach_the_tones_range();
    volumes_are_the_library_arithmetic();
    interpolation_passes_a_constant();
    interpolation_starts_on_a_sample();
    sinc_leaves_the_least_image();
    hardware_reverb_filters_what_legacy_folds();
    a_cleared_reverb_has_no_tail();
    tanks_are_sized_from_the_room();
    enhanced_reverb_rings_and_dies();
    reverb_changes_mode_without_an_old_tail();
    cd_input_plays_at_its_own_rate();
    wav_files_read_back();
    if (failures == 0)
        std::printf("sound_dsp: all passed\n");
    return failures == 0 ? 0 : 1;
}
