#ifndef KF_RUNTIME_RUNTIME_H
#define KF_RUNTIME_RUNTIME_H

// Internal interfaces of the transitional PlayStation library runtime.

#include <kf/platform/types.h>

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>

#include "linked_section.h"

namespace kf::psx {
enum class Program : u8 { Psx, Open, Game, End, Count };

// Captures each program's initialized data before any program runs.
void programs_capture_initial_state();
// Where the program's globals are linked.
LinkedGlobals program_globals(Program program);
// Those of GAME's region code modules, by region.
constexpr std::size_t area_module_count = 8;
LinkedGlobals area_module_globals(std::size_t region);
// The heap of the program running now, headers and all; empty before InitHeap.
std::span<unsigned char> heap_bytes();
// Runs PSX.EXE's main; it loads and executes the other programs through Exec.
void programs_run_boot();
// Leaves the running program where it stands, from inside a VSync of its own,
// and runs next: for a save state loaded on the title. Nothing of the port's
// with a destructor may be on the stack.
[[noreturn]] void program_abandon_for(Program next);

// Opens the player's image (.cue, .bin, .iso or .chd) and checks that it is King's
// Field, SLUS-00158, and whole. Returns why it cannot be used, in words for the
// player, with no disc open; or nothing, and the reads below work.
[[nodiscard]] std::optional<std::string> disc_open(const std::string &path);
bool disc_read_sector(u32 lba, u8 *destination);
inline constexpr std::size_t disc_raw_sector_bytes = 2352;
// Reads a whole raw sector (sync, header, subheader, data); false when the
// image holds only 2048-byte data sectors or the read fails.
bool disc_read_raw_sector(u32 lba, std::span<u8, disc_raw_sector_bytes> destination);
// Looks up an ISO9660 path such as "\\OP\\OP.D;1" (separators may be / or \).
bool disc_find(const char *path, u32 *lba, u32 *size);

// Hardware-style events: raising queues a delivery for each open, enabled
// matching event; delivery happens at safe points (vertical blank and when
// leaving a critical section), never in the middle of unrelated game code.
inline constexpr unsigned int event_class_cdrom = 0xf0000003;
inline constexpr unsigned int event_class_vsync_counter = 0xf2000003;
inline constexpr unsigned int event_class_card = 0xf4000001;
inline constexpr int event_spec_interrupt = 0x0002;
inline constexpr int event_spec_cd_complete = 0x0020;
inline constexpr int event_spec_cd_data_ready = 0x0040;
void interrupt_raise(unsigned int descriptor, int spec);
void interrupts_dispatch();
bool interrupt_enabled(unsigned int descriptor, int spec);
// Continues an interrupt-driven sector stream; returns false when idle.
bool cd_service_stream();
// The bytes of the movie frame StGetNext handed out, from start to its end;
// empty when start is not inside that frame.
std::span<const u8> cd_stream_frame(const void *start);

// The light colours (SetColorMatrix's), a row a colour channel and a column a
// light, 4096 as 1: moved share_q12 of the way to toward, until next set.
using LightColors = std::array<std::array<s16, 3>, 3>;
void geometry_blend_light_colors(const LightColors &toward, s32 share_q12);
// Stops a movie's stream, for a program started over the one playing it.
void cd_stop_stream();

// Called from VSync: presents the display area and advances the frame clock.
void gpu_present();
void sound_update();

[[noreturn]] void unimplemented(const char *function);
void warn_once(const char *function);
}

#endif // KF_RUNTIME_RUNTIME_H
