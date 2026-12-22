#include <kf/platform/game_hooks.h>
#include <kf/platform/gold_pickup.h>

namespace kf {
namespace {
GoldPickupOptions options;
} // namespace

void gold_pickup_set_options(const GoldPickupOptions &changed) { options = changed; }
} // namespace kf

// Game thread: port/game/gold_pickup.cpp.
extern "C" int kf_hook_gold_without_press(void) { return kf::options.enabled ? 1 : 0; }
