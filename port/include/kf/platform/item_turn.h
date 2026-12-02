#ifndef KF_PLATFORM_ITEM_TURN_H
#define KF_PLATFORM_ITEM_TURN_H

// Turning the menu's item preview by hand: while the right stick is pushed,
// it turns the item about the vertical in place of the game's spin, and tips it
// toward or away from the eye, up to a quarter turn; let go, the spin resumes
// and the tip eases back. Verdite2's ItemTurn, for the preview only. GAME's
// menu_update_item_preview asks kf_hook_item_preview_turn (game_hooks.h) each
// time it draws the preview. Game thread.

#include <kf/platform/analog.h>
#include <kf/platform/types.h>

namespace kf {
struct ItemTurnOptions {
    bool enabled = true;    // controls.item_turn
    float turn_rate = 96.0f; // angle units (4096 a turn) a draw at full deflection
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
    // One draw of the preview with these sticks; deadzone as the analog look's.
    PreviewTurn update(RawSticks sticks, float deadzone);
    void reset() { tilt_ = 0; }

private:
    ItemTurnOptions options_;
    s32 tilt_ = 0;
};
}

#endif // KF_PLATFORM_ITEM_TURN_H
