// The bow rumble's hook and settings (kf/platform/bow_rumble.h); the rumble is
// in bow_rumble.cpp, which tests on its own.
#include <kf/platform/bow_rumble.h>
#include <kf/platform/game_bridge.h>
#include <kf/platform/host.h>

namespace kf {
namespace {
BowRumble rumble;
Rumble last;
} // namespace

void bow_rumble_set_options(const BowRumbleOptions &options) { rumble = BowRumble(options); }

// Game thread.
void bow_rumble_between_updates() {
    const KfBow bow = kf_game_bow();
    const Rumble now = rumble.update({bow.held != 0, bow.loosed != 0, bow.clock}, host_clock_ns());
    if (now.low == 0 && now.high == 0 && last.low == 0 && last.high == 0)
        return; // still: leave the pad alone
    host_rumble(now.low, now.high);
    last = now;
}
} // namespace kf
