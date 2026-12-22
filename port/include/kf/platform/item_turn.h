#ifndef KF_PLATFORM_ITEM_TURN_H
#define KF_PLATFORM_ITEM_TURN_H

// Turning an item by hand: while the right stick is pushed, the menu's item
// preview turns about the vertical in place of the game's spin and tips toward
// or away from the eye, up to a quarter turn; let go, the spin resumes and the
// tip eases back. The item held up on pickup turns the same way, without the
// tip. Verdite2's ItemTurn. GAME asks kf_hook_item_preview_turn and
// kf_hook_item_pickup_turn (game_hooks.h) each time it draws. Game thread.

#include <kf/platform/analog.h>
#include <kf/platform/gyro.h>
#include <kf/platform/types.h>

namespace kf {
struct ItemTurnOptions {
    bool enabled = true;    // controls.item_turn
    float turn_rate = 96.0f; // angle units (4096 a turn) a draw at full deflection
    bool gyro = true;       // controls.item_turn_gyro: the pad's gyroscope turns it too
};
void item_turn_set_options(const ItemTurnOptions &options);

struct PreviewTurn {
    bool holding; // the player is turning it: their step replaces the spin's
    s32 yaw_step;
    s32 tilt; // added to the drawn x angle, about the camera's right
};

class PreviewTurner {
public:
    explicit PreviewTurner(ItemTurnOptions options = {}) : options_(options) {}
    // One draw of the preview with these sticks (deadzone as the analog
    // look's) and the gyroscope's turn since the last draw, which turns the
    // item as the pad turns, one to one, on top of the stick.
    PreviewTurn update(RawSticks sticks, float deadzone, GyroTurn gyro = {});
    void reset() { tilt_ = 0; }

private:
    ItemTurnOptions options_;
    s32 tilt_ = 0;
};
}

#endif // KF_PLATFORM_ITEM_TURN_H
