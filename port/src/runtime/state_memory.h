#ifndef KF_RUNTIME_STATE_MEMORY_H
#define KF_RUNTIME_STATE_MEMORY_H

// GAME's own memory in a save state, and how the pointers in it survive.
//
// The memory is a few whole regions: the sections GAME's variables and its
// region modules' are linked into, and the heap it allocates from. They are
// saved as they are, byte for byte, so nothing can be forgotten.
//
// A pointer in them is only right in the process that wrote it: the program and
// the heap are somewhere else each time. So each is written as what it points
// at, and made again from that on a load. GAME points at three kinds of thing:
//
//   memory    a place in one of the regions: the region and the offset
//   linked    something fixed that the linker already pointed one of GAME's
//             variables at (a dispatch table's function): that variable's place
//   routine   a function GAME hands out as it runs (a disc request's callback):
//             its name, from the list in port/game/state_routines.cpp
//
// None of these says where code is, so a state outlives a new build as long as
// GAME's variables keep their places (machine_layout).
//
// Where the pointers are is found, not listed: every aligned word whose value
// lies inside the running program or the heap is one. On a 64-bit host those
// few megabytes are about one part in 10^13 of the values a word can have, so
// other data is not taken for a pointer; on a 32-bit host it would be, and
// there are no save states there. A word that points into the program at
// anything but the three kinds refuses the save, naming the place: a routine
// is missing from the list. A pointer left over to somewhere outside both (a
// dead stack frame) is kept as the number it is.
//
// Game thread.

#include <kf/platform/types.h>

#include <cstddef>
#include <optional>
#include <vector>

namespace kf::psx {
// Before any program runs: notes what the linker pointed GAME's variables at.
void state_memory_start();

enum class AddressKind : u16 { null, memory, linked, routine };
struct SavedAddress {
    AddressKind kind = AddressKind::null;
    u16 region = 0; // memory, linked
    u32 offset = 0; // memory, linked: in the region; routine: its name's hash
};
static_assert(sizeof(SavedAddress) == 8);

// Nothing when it is none of the kinds.
std::optional<SavedAddress> address_save(const void *address);
// The address here; nothing when this program has no such place, or fewer than
// bytes are left in the region after it.
std::optional<void *> address_load(SavedAddress saved, std::size_t bytes);

// All of that memory as it is now, to be put back within the same run, before any time has passed for GAME.
class MemoryCopy {
public:
    MemoryCopy();
    // Writes only what has changed since.
    void put_back() const;

private:
    std::vector<char> bytes_;
};
}

#endif // KF_RUNTIME_STATE_MEMORY_H
