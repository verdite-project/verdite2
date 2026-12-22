#include <kf/platform/noclip.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kf {
namespace {
constexpr double full_turn = 4096.0;
constexpr double tile = 2048.0;
// A tile inside each edge, so the player's own cells are always in the map.
constexpr double lowest_side = tile;
constexpr double highest_side = 79.0 * tile - 1.0;
// The floors go from 0 up to 255 steps of 128 above it (-32640).
constexpr double highest_point = -50000.0;
constexpr double lowest_point = 10000.0;
constexpr double pitch_limit = 700.0; // PLAYER_CAMERA_PITCH_LIMIT
constexpr double instant_s = 1e-4;

double radians(double angle) { return angle * (2.0 * std::numbers::pi / full_turn); }

// A first-order lag's share of the way to its target in elapsed_s.
double lag_share(double constant_s, double elapsed_s) {
    return constant_s <= instant_s ? 1.0 : 1.0 - std::exp(-elapsed_s / constant_s);
}

double wrapped(double angle) { // -2048..2048
    return std::remainder(angle, full_turn);
}

FlightPoint wanted_velocity(const FlightInput &input, ViewAngles view, const FlightOptions &options) {
    const double rate = options.speed_per_s * (input.fast ? options.fast_multiplier : 1.0);
    const double strafe = options.invert_strafe ? -input.strafe : input.strafe;
    const double up = options.invert_rise ? 1.0 : -1.0; // y grows downward
    const double yaw = radians(view.yaw), right = radians(view.yaw - full_turn / 4.0), pitch = radians(view.pitch);
    const double level = std::cos(pitch), dive = std::sin(pitch);
    return {(-std::sin(yaw) * input.forward * level - std::sin(right) * strafe) * rate,
            (input.rise * up - input.forward * dive * up) * rate,
            (std::cos(yaw) * input.forward * level + std::cos(right) * strafe) * rate};
}
} // namespace

FlightPoint flight_bounded(FlightPoint point) {
    return {std::clamp(point.x, lowest_side, highest_side), std::clamp(point.y, highest_point, lowest_point),
            std::clamp(point.z, lowest_side, highest_side)};
}

void NoclipFlight::begin(FlightPoint at) {
    at_ = at;
    velocity_per_s_ = {};
}

FlightPoint NoclipFlight::step(const FlightInput &input, ViewAngles view, const FlightOptions &options, double glide_s,
                               double elapsed_s) {
    const FlightPoint wanted = wanted_velocity(input, view, options);
    const double share = lag_share(glide_s, elapsed_s);
    velocity_per_s_.x += (wanted.x - velocity_per_s_.x) * share;
    velocity_per_s_.y += (wanted.y - velocity_per_s_.y) * share;
    velocity_per_s_.z += (wanted.z - velocity_per_s_.z) * share;
    at_ = flight_bounded({at_.x + velocity_per_s_.x * elapsed_s, at_.y + velocity_per_s_.y * elapsed_s,
                          at_.z + velocity_per_s_.z * elapsed_s});
    return at_;
}

ViewAngles TrailingView::step(ViewAngles turned, double trail_s, double elapsed_s) {
    if (!started_) {
        started_ = true;
        target_yaw_ = shown_yaw_ = turned.yaw;
        target_pitch_ = shown_pitch_ = turned.pitch;
        last_ = turned;
        return turned;
    }
    target_yaw_ += wrapped(turned.yaw - last_.yaw);
    // The game holds its own pitch to the limit: past it the target would run away.
    target_pitch_ = std::clamp(target_pitch_ + (turned.pitch - last_.pitch), -pitch_limit, pitch_limit);
    const double share = lag_share(trail_s, elapsed_s);
    shown_yaw_ += (target_yaw_ - shown_yaw_) * share;
    shown_pitch_ += (target_pitch_ - shown_pitch_) * share;
    // Whole turns come off both, so a long session keeps its precision.
    const double turns = std::trunc(target_yaw_ / full_turn) * full_turn;
    target_yaw_ -= turns;
    shown_yaw_ -= turns;
    last_ = {static_cast<s32>(std::lround(shown_pitch_)), static_cast<s32>(std::lround(wrapped(shown_yaw_)))};
    return last_;
}
} // namespace kf
