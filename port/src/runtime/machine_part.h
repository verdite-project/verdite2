#ifndef KF_RUNTIME_MACHINE_PART_H
#define KF_RUNTIME_MACHINE_PART_H

// One owner's share of the running game's state (kf/platform/machine_state.h).
// Each module of the runtime that keeps something for the game serves one, and
// machine_state.cpp lists them.

#include <verdite/byte_stream.h>

#include <functional>
#include <string>

namespace kf::psx {
struct MachinePart {
    const char *name; // the block's, in the file
    // Writes the state; returns why it cannot be, or an empty string.
    std::string (*capture)(verdite::ByteWriter &out);
    // Reads and checks what capture wrote, changing nothing. Returns what puts
    // it back, or null when it is not one. What is read may be borrowed from
    // the reader's bytes, which outlive the call to put it back.
    std::function<void()> (*read)(verdite::ByteReader &in);
};

extern const MachinePart memory_part;   // state_memory.cpp
extern const MachinePart clock_part;    // etc.cpp: the clock and the vertical blanks
extern const MachinePart kernel_part;   // kernel.cpp: events, interrupts, rand
extern const MachinePart drive_part;    // cd.cpp
extern const MachinePart geometry_part; // gte.cpp
extern const MachinePart graphics_part; // gpu.cpp: the drawing state, the packets' handles
extern const MachinePart video_part;    // gpu.cpp: video memory
extern const MachinePart water_part;    // water.cpp: how far its waves have run
extern const MachinePart sound_part;    // sound.cpp: LIBSND's tables and the mixer
}

#endif // KF_RUNTIME_MACHINE_PART_H
