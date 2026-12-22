#ifndef KF_PLATFORM_AREA_WARP_H
#define KF_PLATFORM_AREA_WARP_H

// A warp to one of the game's eight areas by its own reload, asked for by the
// debug tools or the agent and done before the game's next update. Game thread.

namespace kf {
// Told how it went: why is null when the area is loaded.
using WarpDone = void (*)(int region, const char *why);
// Replaces a warp still waiting. False when there is no such region (0 to 7).
bool area_warp_request(int region, WarpDone done);
// Between two of GAME's updates.
void area_warp_between_updates();
}

#endif // KF_PLATFORM_AREA_WARP_H
