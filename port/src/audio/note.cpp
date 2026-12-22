#include <kf/audio/note.h>

#include <algorithm>
#include <cmath>

namespace kf {
namespace {
constexpr int steps_per_semitone = 16;
constexpr int steps_per_octave = 12 * steps_per_semitone;
constexpr int fine_per_step = 8;
constexpr int register_max = 0x3fff;
constexpr int volume_max = 127;
constexpr int volume_max_squared = volume_max * volume_max;
constexpr int pan_center = 64;

VolumeRegisters panned(VolumeRegisters volume, int pan) {
    if (pan < pan_center)
        volume.right = volume.right * pan / pan_center;
    else
        volume.left = volume.left * (volume_max - pan) / pan_center;
    return volume;
}

// The library squares each side, so that equal steps sound equal.
int squared(int volume) { return volume * volume / register_max; }
} // namespace

u32 note_pitch(int note, int fine, const KfAudioTone &tone) {
    // At most one whole semitone is carried from the fine part.
    const int fine_steps = std::min((fine + tone.center_shift) / fine_per_step, 2 * steps_per_semitone - 1);
    const int steps = (note - tone.center_note) * steps_per_semitone + fine_steps;
    const double pitch = std::floor(pitch_unity * std::exp2(static_cast<double>(steps) / steps_per_octave));
    return static_cast<u32>(std::min(pitch, static_cast<double>(pitch_max)));
}

u32 bent_pitch(int note, int bend, const KfAudioTone &tone) {
    if (bend > 0) {
        constexpr int bend_full = 63;
        const int raised = bend * tone.bend_up;
        return note_pitch(note + raised / bend_full, raised % bend_full * 2, tone);
    }
    if (bend < 0) {
        constexpr int bend_full = 64;
        const int lowered = bend * tone.bend_down; // toward zero, so the remainder is negative
        return note_pitch(note + lowered / bend_full - 1, lowered % bend_full * 2 + 127, tone);
    }
    return note_pitch(note, 0, tone);
}

NoteLevel note_level(int left, int right) {
    left = std::clamp(left, 0, volume_max);
    right = std::clamp(right, 0, volume_max);
    NoteLevel level;
    level.volume = std::max(left, right);
    if (left > right)
        level.pan = right * pan_center / left;
    else if (right > left)
        level.pan = volume_max - left * pan_center / right;
    return level;
}

VolumeRegisters note_volume(const NoteLevel &level, int bank_volume, const KfAudioProgram &program,
                            const KfAudioTone &tone) {
    const int banked = level.volume * bank_volume * register_max / volume_max_squared;
    const int toned = banked * program.volume * tone.volume / volume_max_squared;
    VolumeRegisters volume{toned * level.sequence_left / volume_max, toned * level.sequence_right / volume_max};
    volume = panned(volume, tone.pan);
    volume = panned(volume, program.pan);
    volume = panned(volume, level.pan);
    return {squared(volume.left), squared(volume.right)};
}
} // namespace kf
