#include <kf/platform/item_turn.h>

#include <verdite/stick.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace kf {
namespace {
constexpr float tilt_limit = 1024.0f;         // a quarter turn: the top or the underside
constexpr std::uint64_t spin_resumes_ms = 1500; // after the last turn
constexpr std::uint64_t gone_ms = 250;        // longer between draws, and it was put away
constexpr std::uint64_t longest_draw_ms = 100;

using Rotation = std::array<std::array<double, 3>, 3>;

Rotation operator*(const Rotation &a, const Rotation &b) {
    Rotation product{};
    for (std::size_t row = 0; row < 3; ++row)
        for (std::size_t column = 0; column < 3; ++column)
            for (std::size_t i = 0; i < 3; ++i)
                product[row][column] += a[row][i] * b[i][column];
    return product;
}

constexpr double radians_per_unit = 2.0 * std::numbers::pi / 4096.0;

// The game's own three (matrix_set_rotation_x, _y, _z).
Rotation about_x(double units) {
    const double c = std::cos(units * radians_per_unit), s = std::sin(units * radians_per_unit);
    return {{{1, 0, 0}, {0, c, -s}, {0, s, c}}};
}
Rotation about_y(double units) {
    const double c = std::cos(units * radians_per_unit), s = std::sin(units * radians_per_unit);
    return {{{c, 0, -s}, {0, 1, 0}, {s, 0, c}}};
}
Rotation about_z(double units) {
    const double c = std::cos(units * radians_per_unit), s = std::sin(units * radians_per_unit);
    return {{{c, -s, 0}, {s, c, 0}, {0, 0, 1}}};
}

s32 units_of(double radians) { return static_cast<s32>(std::lround(radians / radians_per_unit)) & 0xFFF; }

// The angles about_y(y) * about_x(x) * about_z(z) was made from.
ItemAngles angles_of(const Rotation &m) {
    const double x = std::asin(std::clamp(-m[1][2], -1.0, 1.0));
    constexpr double straight_up = 1e-9; // y and z turn about one axis there: z is taken as 0
    if (std::hypot(m[1][0], m[1][1]) <= straight_up)
        return {units_of(x), units_of(std::atan2(m[2][0], m[0][0])), 0};
    return {units_of(x), units_of(std::atan2(-m[0][2], m[2][2])), units_of(std::atan2(m[1][0], m[1][1]))};
}
} // namespace

void ItemTurner::reset() {
    tilt_ = 0.0f;
    step_carry_ = 0.0f;
    drawn_ = turned_ = false;
}

ItemTurn ItemTurner::update(const TurnInputs &inputs, std::uint64_t now_ms) {
    if (!options_.enabled)
        return {false, 0, 0};
    if (drawn_ && now_ms - drawn_ms_ >= gone_ms)
        reset();
    const std::uint64_t elapsed_ms = drawn_ ? std::min(now_ms - drawn_ms_, longest_draw_ms) : 0;
    drawn_ = true;
    drawn_ms_ = now_ms;

    const AnalogOptions &look = inputs.look;
    const verdite::StickAxes stick = look.enabled ? verdite::shape_stick({inputs.sticks.right_x, inputs.sticks.right_y},
                                                                         {look.look_deadzone, look.look_curve})
                                                  : verdite::StickAxes{};
    const float stick_units = options_.turn_per_s * static_cast<float>(elapsed_ms) / 1000.0f;
    const GyroTurn gyro = options_.gyro ? inputs.gyro : GyroTurn{};
    // The pad turned left brings the near side right; tipped back, down.
    const float right = stick.x * stick_units * look.turn_sensitivity * (look.invert_turn ? -1.0f : 1.0f) +
                        gyro.yaw + inputs.mouse.right;
    const float down = stick.y * stick_units * look.pitch_sensitivity * (look.invert_pitch ? -1.0f : 1.0f) +
                       gyro.pitch + inputs.mouse.down;
    if (inputs.gripped || right != 0.0f || down != 0.0f || stick.x != 0.0f || stick.y != 0.0f) {
        turned_ = true;
        turned_ms_ = now_ms;
    }
    tilt_ = std::clamp(tilt_ + down, -tilt_limit, tilt_limit);
    step_carry_ += right;
    const float step = std::trunc(step_carry_);
    step_carry_ -= step;
    return {turned_ && now_ms - turned_ms_ < spin_resumes_ms, static_cast<s32>(step),
            static_cast<s32>(std::lround(tilt_))};
}

s32 ItemTurner::ease_tilt_back() {
    constexpr float kept_a_draw = 0.65f; // the way back is at least nine draws
    tilt_ *= kept_a_draw;
    return static_cast<s32>(tilt_);
}

ItemAngles item_angles_tipped(ItemAngles drawn, s32 view_yaw, s32 tilt) {
    if (tilt == 0)
        return drawn;
    return angles_of(about_y(view_yaw) * about_x(tilt) * about_y(-view_yaw) * about_y(drawn.y) * about_x(drawn.x) *
                     about_z(drawn.z));
}
} // namespace kf
