#include <kf/platform/area_warp.h>
#include <kf/platform/game_bridge.h>

#include <optional>
#include <utility>

namespace kf {
namespace {
struct Warp {
    int region;
    WarpDone done;
};
std::optional<Warp> waiting;
} // namespace

bool area_warp_request(int region, WarpDone done) {
    if (region < 0 || region >= KF_GAME_REGION_COUNT)
        return false;
    waiting = Warp{region, done};
    return true;
}

void area_warp_between_updates() {
    if (const auto warp = std::exchange(waiting, std::nullopt))
        warp->done(warp->region, kf_game_warp(warp->region));
}
} // namespace kf
