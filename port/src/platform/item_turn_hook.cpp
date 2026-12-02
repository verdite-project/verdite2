// The item turn's hook and settings (kf/platform/item_turn.h); the turner is
// in item_turn.cpp, which tests on its own.
#include <kf/platform/item_turn.h>
#include <kf/platform/game_hooks.h>
#include <kf/platform/host.h>

namespace kf {
namespace {
PreviewTurner turner;
PreviewTurner pickup_turner;
} // namespace

void item_turn_set_options(const ItemTurnOptions &options) {
    turner = PreviewTurner(options);
    pickup_turner = PreviewTurner(options);
}
} // namespace kf

// Game thread: menu_update_item_preview.
extern "C" KfPreviewTurn kf_hook_item_preview_turn(void) {
    const kf::PreviewTurn turn =
        kf::turner.update(kf::host_read_sticks(), kf::analog_options().look_deadzone, kf::host_take_gyro());
    return {turn.holding ? 1 : 0, turn.yaw_step, turn.tilt};
}

// Game thread: event_map_object_interact's hold.
extern "C" KfPreviewTurn kf_hook_item_pickup_turn(void) {
    const kf::PreviewTurn turn =
        kf::pickup_turner.update(kf::host_read_sticks(), kf::analog_options().look_deadzone, kf::host_take_gyro());
    return {turn.holding ? 1 : 0, turn.yaw_step, 0};
}
