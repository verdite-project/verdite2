#ifndef KF_PLATFORM_PREVIEW_DRAG_H
#define KF_PLATFORM_PREVIEW_DRAG_H

// Dragging the menu's item preview with the mouse, main's ItemTurn.Grab: a left
// press on the model takes hold of it until the button comes up, wherever the
// mouse goes, and the menu gets neither the press nor the motion.
//
// Knows nothing of the window or the game: positions are in the game's pixels,
// and time is passed in. Game thread.

#include <kf/platform/item_turn.h>
#include <kf/platform/menu_pointer.h>

#include <cstdint>

namespace kf {
class PreviewDrag {
public:
    static constexpr float units_per_px = 16; // a half turn for 128 pixels
    static constexpr float slack_px = 6;      // round the model
    // A preview drawn longer ago than this is no longer on screen.
    static constexpr std::uint64_t stale_ns = 250'000'000;

    // The model as it was just drawn.
    void drawn(MenuRect box, std::uint64_t now_ns);
    // Another item, or none: whatever is held is let go.
    void forget();

    // A left press. True when it took hold, and is not the menu's.
    bool press(MenuPoint at, std::uint64_t now_ns);
    // The mouse, also outside the picture.
    void move(MenuPoint at);
    void release() { held_ = false; }
    bool held() const { return held_; }
    // The motion since the last call.
    MouseTurn take_turn();

private:
    // A square as large as the model has been: a box that shrinks as the model
    // turns edge-on would miss the next press.
    MenuPoint centre_{};
    float half_px_ = 0; // 0: nothing drawn
    std::uint64_t drawn_ns_ = 0;
    bool held_ = false;
    MenuPoint at_{};
    MouseTurn turn_;
};
} // namespace kf

#endif // KF_PLATFORM_PREVIEW_DRAG_H
