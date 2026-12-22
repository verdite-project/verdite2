#ifndef KF_AUDIO_NOTE_H
#define KF_AUDIO_NOTE_H

// What Sony's sound library writes to the sound processor for a note: its
// pitch and its two volumes, in the library's own whole-number arithmetic
// (SpuVmKeyOn and SsUtKeyOn, read from GAME.EXE).

#include <kf/audio/codec.h>

namespace kf {
// Pitch register units: the source samples a voice moves by each output
// sample, in 4096ths. The processor reads no more than four a sample.
inline constexpr u32 pitch_unity = 0x1000;
inline constexpr u32 pitch_max = 0x4000;

// The step for note, raised by fine 128ths of a semitone (0 to 127), of a tone
// tuned to center_note and center_shift. In steps of a 16th of a semitone.
u32 note_pitch(int note, int fine, const KfAudioTone &tone);
// The same under a pitch bend, -64 (all the way down) to 63.
u32 bent_pitch(int note, int bend, const KfAudioTone &tone);

// A voice's volume registers, 0 to 0x3fff (full scale).
struct VolumeRegisters {
    int left = 0;
    int right = 0;
};
// How loud a note is asked to be, each 0 to 127; pan 0 is left, 64 the centre.
struct NoteLevel {
    int volume = 127;
    int pan = 64;
    int sequence_left = 127;
    int sequence_right = 127;
};
// A sound effect's left and right volumes as the library splits them.
NoteLevel note_level(int left, int right);
VolumeRegisters note_volume(const NoteLevel &level, int bank_volume, const KfAudioProgram &program,
                            const KfAudioTone &tone);
}

#endif // KF_AUDIO_NOTE_H
