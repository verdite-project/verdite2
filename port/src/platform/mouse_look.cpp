#include <kf/platform/mouse_look.h>

#include <cmath>

namespace kf {
void MouseLook::set_options(const MouseLookOptions &options) {
    options_ = options;
    clear();
}

void MouseLook::add_motion(float dx, float dy) {
    if (!options_.enabled || !std::isfinite(dx) || !std::isfinite(dy))
        return;
    // Mouse right turns right, against the game's Left; mouse up looks up, which is the game's minus.
    turn_.pending -= dx;
    pitch_.pending += options_.invert_pitch ? -dy : dy;
}

std::optional<s32> MouseLook::take(Axis &axis, float units_per_pixel) {
    const float wanted = axis.pending * units_per_pixel + axis.carry;
    axis.pending = 0.0f;
    const float whole = std::trunc(wanted);
    axis.carry = wanted - whole;
    if (whole == 0.0f) {
        if (!axis.moved_last)
            return std::nullopt;
        axis.moved_last = false;
        return 0; // stop dead, so the D-pad decay carries nothing
    }
    axis.moved_last = true;
    return static_cast<s32>(whole);
}

std::optional<s32> MouseLook::velocity(AnalogAxis axis) {
    if (!options_.enabled)
        return std::nullopt;
    switch (axis) {
    case AnalogAxis::turn: return take(turn_, options_.turn_per_pixel);
    case AnalogAxis::pitch: return take(pitch_, options_.pitch_per_pixel);
    case AnalogAxis::forward:
    case AnalogAxis::strafe: return std::nullopt;
    }
    return std::nullopt;
}

s32 MouseLook::waiting(AnalogAxis axis) const {
    if (!options_.enabled || (axis != AnalogAxis::turn && axis != AnalogAxis::pitch))
        return 0;
    const Axis &moved = axis == AnalogAxis::turn ? turn_ : pitch_;
    const float per_pixel = axis == AnalogAxis::turn ? options_.turn_per_pixel : options_.pitch_per_pixel;
    return static_cast<s32>(std::trunc(moved.pending * per_pixel + moved.carry));
}

void MouseLook::clear() {
    turn_ = {};
    pitch_ = {};
}
} // namespace kf
