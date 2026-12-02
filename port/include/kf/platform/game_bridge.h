#ifndef KF_PLATFORM_GAME_BRIDGE_H
#define KF_PLATFORM_GAME_BRIDGE_H

// The port's view into GAME.EXE's state, served by port/game/bridge.cpp, which
// is compiled inside GAME with the game's own headers. Game thread only.

#ifdef __cplusplus
extern "C" {
#endif

struct KfGamePlayer {
    int in_area; // 0 until GAME has loaded an area and the player
    int region;  // the loaded region, 0 to 7
    int x, y, z; // world position; y grows downward
    int hp, max_hp, mp, max_mp;
    int yaw, pitch; // the camera's target angles, 4096 a turn
};
struct KfGamePlayer kf_game_player(void);

// The regions with a code module (FDAT.T entries 2, 5, ... 23).
enum { KF_GAME_REGION_COUNT = 8 };

// Loads region through the game's own reload and puts the player on the
// region's objects. Only from kf_hook_game_between_updates. Returns NULL, or
// why it could not.
const char *kf_game_warp(int region);

// Opens the memory card save menu as using a save point does, and returns when
// the player leaves it. Only from kf_hook_game_between_updates. Returns NULL,
// or why it could not.
const char *kf_game_open_save_menu(void);

#ifdef __cplusplus
}
#endif

#endif // KF_PLATFORM_GAME_BRIDGE_H
