// The functions GAME stores in its memory as it runs
// (kf/platform/state_routines.h). Compiled into GAME like an original unit.
#include <kf/psx/libc.h>
#include <kf/platform/state_routines.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/audio.h>
#include <kf/game/callback.h>
#include <kf/game/cd.h>
#include <kf/game/resources.h>
} // namespace kf_game

using namespace kf_game;

#define STATE_ROUTINE(name) {#name, reinterpret_cast<void (*)()>(name)}

extern "C" const KfStateRoutine *kf_game_state_routines(int *count) {
    static const KfStateRoutine routines[] = {
        // The events' handlers (cd_initialize).
        STATE_ROUTINE(cd_vsync_handler),
        STATE_ROUTINE(cd_error_handler),
        STATE_ROUTINE(cd_complete_handler),
        STATE_ROUTINE(cd_data_ready_handler),
        // CdRequest's on_complete.
        STATE_ROUTINE(cd_stream_mark_complete),
        STATE_ROUTINE(audio_vab_stream_callback),
        STATE_ROUTINE(resource_tmd_read_complete),
        STATE_ROUTINE(resource_transition_set_load_map_cells),
        STATE_ROUTINE(resource_transition_set_queue_map_actors),
        STATE_ROUTINE(resource_transition_set_load_map_actors),
        STATE_ROUTINE(resource_transition_set_queue_tim),
        STATE_ROUTINE(resource_transition_set_finish_audio),
    };
    *count = static_cast<int>(sizeof routines / sizeof routines[0]);
    return routines;
}
