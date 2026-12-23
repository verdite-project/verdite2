// The item turn's hooks and settings (kf/platform/item_turn.h); the turner is
// in item_turn.cpp, which tests on its own.
#include <kf/platform/game_hooks.h>
#include <kf/platform/host.h>
#include <kf/platform/item_turn.h>
#include <kf/platform/preview_drag.h>

namespace kf {
namespace {
ItemTurnOptions options;
ItemTurner preview;
int previewed_item = -1;
ItemTurner held;
s32 held_tilt = 0;

std::uint64_t now_ms() {
    constexpr std::uint64_t ns_per_ms = 1000000;
    return host_clock_ns() / ns_per_ms;
}
} // namespace

void item_turn_set_options(const ItemTurnOptions &changed) {
    options = changed;
    preview = ItemTurner(options);
    host_preview_drag().forget();
    held = ItemTurner(options);
}
} // namespace kf

// Game thread: menu_update_item_preview. Its rotation is PSY-Q's RotMatrix,
// which turns the near side left as y grows.
extern "C" KfItemTurn kf_hook_item_preview_turn(int item) {
    using namespace kf;
    PreviewDrag &drag = host_preview_drag();
    if (item != previewed_item) {
        preview.reset();
        drag.forget();
    }
    previewed_item = item;
    const ItemTurn turn = preview.update(
        {host_read_sticks(), analog_options(), host_take_gyro(), drag.take_turn(), drag.held()}, now_ms());
    return {turn.holding ? 1 : 0, -turn.right_step, turn.tilt};
}

// Game thread: port/game/preview_box.cpp.
extern "C" void kf_hook_item_preview_drawn(int x, int y, int width, int height) {
    if (kf::options.enabled)
        kf::host_preview_drag().drawn({x, y, width, height}, kf::host_clock_ns());
}

// Game thread: event_map_object_interact, before the item flies in, and after
// it is put away.
extern "C" void kf_hook_held_item_begin(void) {
    kf::held.reset();
    kf::held_tilt = 0;
    kf::host_set_mouse_for_item(kf::options.enabled);
}
extern "C" void kf_hook_held_item_end(void) { kf::host_set_mouse_for_item(false); }

// Game thread: each frame of the hold. A map object's rotation turns the near
// side right as y grows.
extern "C" KfItemTurn kf_hook_held_item_turn(void) {
    using namespace kf;
    const ItemTurn turn =
        held.update({host_read_sticks(), analog_options(), host_take_gyro(), host_take_mouse_turn(), false}, now_ms());
    held_tilt = turn.tilt;
    return {turn.holding ? 1 : 0, turn.right_step, turn.tilt};
}

// Game thread: each frame of the way back.
extern "C" void kf_hook_held_item_returning(void) { kf::held_tilt = kf::held.ease_tilt_back(); }

// Game thread: render_scene_and_update_resources, for the held item.
extern "C" void kf_hook_held_item_tip(int view_yaw, short *x, short *y, short *z) {
    const kf::ItemAngles tipped = kf::item_angles_tipped({*x, *y, *z}, view_yaw, kf::held_tilt);
    *x = static_cast<short>(tipped.x);
    *y = static_cast<short>(tipped.y);
    *z = static_cast<short>(tipped.z);
}
