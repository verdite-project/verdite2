#ifndef KF_PLATFORM_STATE_ROUTINES_H
#define KF_PLATFORM_STATE_ROUTINES_H

/* The functions GAME stores in its memory as it runs, by name, for the
   pointers in a save state (port/src/runtime/state_memory.h). Served by
   port/game/state_routines.cpp. A name is what states hold: never change one. */

#ifdef __cplusplus
extern "C" {
#endif

struct KfStateRoutine {
    const char *name;
    void (*address)();
};
const struct KfStateRoutine *kf_game_state_routines(int *count);

#ifdef __cplusplus
}
#endif

#endif /* KF_PLATFORM_STATE_ROUTINES_H */
