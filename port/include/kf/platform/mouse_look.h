#ifndef KF_PLATFORM_MOUSE_LOOK_H
#define KF_PLATFORM_MOUSE_LOOK_H

// Mouse look: the mouse's motion turns and pitches the player's view through
// the same per-axis question the analog sticks answer (kf_hook_player_axis).
// The motion between two updates becomes that update's turn, with no easing,
// and the update after the mouse stops answers 0 once, so the game's D-pad
// decay has nothing left to carry.

#include <kf/platform/analog.h>
#include <kf/platform/types.h>

#include <optional>

namespace kf {
// A key that lets the pointer go while the player walks, and takes it back. main's short list:
// one the game or the port uses would be lost to them.
enum class CaptureKey : u8 { none, escape, tab, grave, f9, f10, f12 };

struct MouseLookOptions {
    bool enabled = true;
    float turn_per_pixel = 1.5f;  // angle units (4096 a turn) per pixel of motion
    float pitch_per_pixel = 1.5f;
    bool invert_pitch = false;
    CaptureKey capture_key = CaptureKey::none;
    bool gyro_aim = true; // controls.gyro_aim: a pad's gyroscope aims a drawn bow (gyro.h)
};

class MouseLook {
public:
    void set_options(const MouseLookOptions &options);
    const MouseLookOptions &options() const { return options_; }
    // Motion in pixels, right and down positive. Any thread that owns the host's events.
    void add_motion(float dx, float dy);
    // The turn or pitch velocity for this update, signed as the game's buttons
    // push it (turn: Left, pitch: down); empty when the mouse has nothing to say.
    // Takes that axis's motion. Forward and strafe are always empty.
    std::optional<s32> velocity(AnalogAxis axis);
    // The turn or pitch velocity would answer now, without taking it; 0 when it would be empty.
    [[nodiscard]] s32 waiting(AnalogAxis axis) const;
    // Drops pending motion (focus lost, a menu opened).
    void clear();

private:
    struct Axis {
        float pending = 0.0f;
        float carry = 0.0f;
        bool moved_last = false;
    };
    std::optional<s32> take(Axis &axis, float units_per_pixel);
    MouseLookOptions options_;
    Axis turn_, pitch_;
};
}

#endif // KF_PLATFORM_MOUSE_LOOK_H
