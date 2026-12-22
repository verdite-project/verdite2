#include <kf/platform/look_lead.h>

#include <algorithm>

namespace kf {
namespace {
constexpr int pitch_limit = 700; // PLAYER_CAMERA_PITCH_LIMIT

int angle_delta(int from, int to) {
    constexpr int half_turn = 0x800, wrap_mask = 0xfff;
    return ((to - from + half_turn) & wrap_mask) - half_turn;
}

SVECTOR angles(int pitch, int yaw) { return {static_cast<s16>(pitch), static_cast<s16>(yaw), 0, 0}; }

// No more than the view turned, and the same way: the game holds the pitch at its limit, and a turn can be refused.
int within_turn(int taken, int turned) { return std::clamp(taken, std::min(0, turned), std::max(0, turned)); }
} // namespace

void LookLead::taken(LookTurn turn) {
    taken_.pitch += turn.pitch;
    taken_.yaw += turn.yaw;
}

SVECTOR LookLead::drawn(const std::optional<CameraPose> &camera) {
    SVECTOR out{};
    if (camera && last_)
        out = angles(within_turn(taken_.pitch, angle_delta(last_->vx, camera->rotation.vx)),
                     within_turn(taken_.yaw, angle_delta(last_->vy, camera->rotation.vy)));
    taken_ = {};
    if (camera)
        last_ = camera->rotation;
    return out;
}

SVECTOR LookLead::pending(LookTurn waiting) const {
    if (!last_)
        return {};
    const int at = angle_delta(0, last_->vx);
    const int pitch = std::clamp(at + waiting.pitch + taken_.pitch, std::min(at, -pitch_limit), std::max(at, pitch_limit)) - at;
    return angles(pitch, waiting.yaw + taken_.yaw);
}

void LookLead::clear() { taken_ = {}; }
} // namespace kf
