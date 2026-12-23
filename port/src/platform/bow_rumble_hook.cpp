// The bow rumble's hook and settings (kf/platform/bow_rumble.h); the rumble is
// in bow_rumble.cpp, which tests on its own.
#include <kf/platform/bow_rumble.h>
#include <kf/platform/game_bridge.h>
#include <kf/platform/host.h>

namespace kf {
namespace {
BowRumble rumble;
} // namespace

void bow_rumble_set_options(const BowRumbleOptions &options) { rumble = BowRumble(options); }

void bow_rumble_between_updates() {
    const KfBow bow = kf_game_bow();
    rumble.update({bow.held != 0, bow.loosed != 0, bow.clock}, host_clock_ns());
}

std::optional<RumbleWave> bow_rumble_wave() { return rumble.wave(host_clock_ns()); }
} // namespace kf
