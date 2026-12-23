#ifndef KF_PLATFORM_ITEM_TURN_H
#define KF_PLATFORM_ITEM_TURN_H

// Turning an item by hand, main's ItemTurn: the menu's item preview and the
// item held up on pickup. The right stick, the pad's gyroscope and the mouse (a
// drag of the preview, the captured mouse on a pickup) turn it about the vertical in place of the game's
// spin and tip it toward or away from the eye, up to a quarter turn. Moving
// right brings the side nearest the eye to the right, moving down brings it
// down. Left alone for a second and a half, the spin resumes. GAME asks through
// game_hooks.h each time it draws. Game thread.

#include <kf/platform/analog.h>
#include <kf/platform/gyro.h>
#include <kf/platform/types.h>

#include <cstdint>

namespace kf {
struct ItemTurnOptions {
    bool enabled = true;        // controls.item_turn
    float turn_per_s = 2048.0f; // angle units (4096 a turn) at full deflection
    bool gyro = true;           // controls.item_turn_gyro: the pad's gyroscope turns it too
};
void item_turn_set_options(const ItemTurnOptions &options);

// The mouse's motion as a turn, in angle units, right and down positive.
struct MouseTurn {
    float right = 0.0f, down = 0.0f;
};

// What the player's hands did since the last draw. The stick is shaped, scaled
// and inverted as the look is.
struct TurnInputs {
    RawSticks sticks{};
    AnalogOptions look{};
    GyroTurn gyro{};
    MouseTurn mouse{};
    bool gripped = false; // the mouse has hold of it: no spin, even while it is still
};

struct ItemTurn {
    bool holding;   // the player is turning it: their step replaces the spin's
    s32 right_step; // the side nearest the eye goes right by this
    s32 tilt;       // about the camera's right; positive brings the near side down
};

class ItemTurner {
public:
    explicit ItemTurner(ItemTurnOptions options = {}) : options_(options) {}
    // One draw of the item at now_ms.
    ItemTurn update(const TurnInputs &inputs, std::uint64_t now_ms);
    // One draw of an item on its way back: what is left of the tip.
    s32 ease_tilt_back();
    // Another item, or the same one shown afresh.
    void reset();

private:
    ItemTurnOptions options_;
    float tilt_ = 0.0f;
    float step_carry_ = 0.0f;
    bool drawn_ = false, turned_ = false;
    std::uint64_t drawn_ms_ = 0, turned_ms_ = 0;
};

// A map object's drawn angles (matrix_set_rotation_yxz, 4096 a turn).
struct ItemAngles {
    s32 x, y, z;
};
// Those angles tipped about the right of a camera facing view_yaw, outside the
// object's own rotation, so it tips toward the eye however far it has spun.
ItemAngles item_angles_tipped(ItemAngles drawn, s32 view_yaw, s32 tilt);
}

#endif // KF_PLATFORM_ITEM_TURN_H
