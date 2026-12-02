#ifndef KF_PLATFORM_GAME_HOOKS_H
#define KF_PLATFORM_GAME_HOOKS_H

// Calls from the original game code into the port. Each call site is a line
// in patches/; the functions are C so the game's namespaces do not matter.

#ifdef __cplusplus
extern "C" {
#endif

// GAME's main loop, before each update: where the game itself may reload an
// area, so requests that reload one run here.
void kf_hook_game_between_updates(void);

#ifdef __cplusplus
}
#endif

#endif // KF_PLATFORM_GAME_HOOKS_H
