#ifndef KF_AUDIO_SOUND_STATE_H
#define KF_AUDIO_SOUND_STATE_H

// The mixer in a save state: its banks and scores whole, and every voice, echo
// and volume to the sample, so a loaded game sounds on where the saved one was.
// The game asks which voices are still sounding, so this is part of its state
// and not only of what is heard.
//
// Banks and scores are known by their place in a state's two lists.
//
// Game thread.

#include <kf/audio/sound.h>

#include <verdite/byte_stream.h>

#include <functional>
#include <optional>
#include <vector>

namespace kf {
inline constexpr int no_sound_place = -1;
int sound_bank_place(const SoundBank *bank);
int sound_sequence_place(const MusicSequence *sequence);

void sound_state_write(verdite::ByteWriter &out);

struct SoundStateRead {
    struct Bank {
        SoundBank *bank;
        bool owned; // someone besides its scores holds it, and will release it
    };
    std::vector<Bank> banks;
    std::vector<MusicSequence *> sequences;
    // Replaces everything the mixer has; until then the mixer does not know the
    // lists, and they go when this does. Call it once at most.
    std::function<void()> put_back;
};
// Nothing when it is not a mixer's state; changes nothing.
std::optional<SoundStateRead> sound_state_read(verdite::ByteReader &in);
}

#endif // KF_AUDIO_SOUND_STATE_H
