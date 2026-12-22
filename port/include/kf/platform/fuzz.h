#ifndef KF_PLATFORM_FUZZ_H
#define KF_PLATFORM_FUZZ_H

// KF2's side of libverdite's fuzzer and state trace: the presses, macros,
// invariants and trace regions. A run is seeded random play, headless and under
// turbo, so it replays exactly. Run many at once with scripts/fuzz.py; see
// "Fuzzing" in docs/verdite-port.md.
//
//     KF_FUZZ=<seed>              on, with this seed (the game's rand too, unless KF_FUZZ_GAME_SEED)
//     KF_FUZZ_TICKS=72000         console-clock ticks (60 a second) of play before a clean exit
//     KF_FUZZ_REPLAY=<file>       press a recording back instead of the policy
//     KF_FUZZ_OUT=fuzz-input.log  where the recording goes
//     KF_FUZZ_STOP=1              exit 3 at the first violation
//     KF_FUZZ_MACROS=0            no chance macros (warp), only the pad
//     KF_FUZZ_MACRORATE=100       every macro's chance, in percent
//     KF_FUZZ_SKIP=vitals,...     invariants turned off, by name
//     KF_FUZZ_STATUS=3600         ticks between status lines
//     KF_FUZZ_GAME_SEED=<n>       the game's own rand seed
//     KF_TRACE=<file>             a state trace, one line per update (with or without the fuzzer)
//
// Everything runs on the game thread.

#include <kf/platform/types.h>

#include <cstdint>

namespace kf {
// Before host_start: reads the switches, turns turbo on for a run.
void fuzz_configure();
// After host_start: starts the run or the trace; nothing when neither is asked for.
void fuzz_start();
// Every host poll.
void fuzz_poll();
// The pad buttons the fuzzer holds now (PlayStation pad bits), or'd into the pad.
u32 fuzz_buttons();
// Between two of GAME's updates (kf_hook_game_between_updates): macros, invariants, the trace.
void fuzz_between_updates();
// A save state was loaded: the run goes on from that update, at the console
// clock's time now. A replay skips what it recorded before, and counts its
// KF_FUZZ_TICKS from here.
void fuzz_resume(std::uint64_t updates);
}

#endif // KF_PLATFORM_FUZZ_H
