#include <kf/audio/spatial_aim.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kf {
namespace {
constexpr float pi = std::numbers::pi_v<float>;
constexpr float radians_per_angle_unit = 2 * pi / 4096;
constexpr float volume_max = 127;
// The game divides a 4096ths sine by 3400, so a centred sound is 0.852 an ear.
constexpr float game_pan_scale = 4096.0f / 3400.0f;
const float centre_level = std::sin(pi / 4) * game_pan_scale;

constexpr float head_delay_frames = 0.0875f / 343 * mixer_rate_hz; // radius over the speed of sound
constexpr float side_difference = 0.5f;  // 4.8 dB between the ears at the side, at constant power
constexpr float rear_depth = 0.5f;       // the behind low-pass straight behind
constexpr float near_distance = 0x400;   // half a map cell

struct Offset {
    float x, y, z;
    [[nodiscard]] float across() const { return std::hypot(x, z); }
    [[nodiscard]] float distance() const { return std::hypot(across(), y); }
};
Offset offset_to(const SoundSource &source, const Listener &listener) {
    const auto apart = [](int to, int from) { return static_cast<float>(to) - static_cast<float>(from); };
    return {apart(source.position.x, listener.position.x), apart(source.position.y, listener.position.y),
            apart(source.position.z, listener.position.z)};
}

// The game's law (audio_play_spatial): linear to nothing at the fade distance.
float level_at(const SoundSource &source, float distance) {
    if (source.fade_distance <= 0)
        return 0;
    const float fade = static_cast<float>(source.fade_distance);
    const float near = std::max(0.0f, (fade - distance) / fade);
    return std::min(volume_max, near * static_cast<float>(source.volume) * (source.on_other_layer ? 0.5f : 1.0f));
}

// An ear's delay and shadow, from the angle between the source and the ear's own axis.
EarTarget ear_around_head(float level, float angle) {
    const float path = angle < pi / 2 ? 1 - std::cos(angle) : angle - pi / 2 + 1;
    return {level, head_delay_frames * path, 1.05f + 0.95f * std::cos(angle * 1.2f)};
}

SpatialTarget headphones_target(const SoundDirection &from, float level) {
    const float side = std::clamp(from.left, -1.0f, 1.0f);
    const float centred = level * centre_level;
    return {ear_around_head(centred * std::sqrt(1 + side_difference * side), std::acos(side)),
            ear_around_head(centred * std::sqrt(1 - side_difference * side), std::acos(-side))};
}

SpatialTarget speakers_target(const SoundDirection &from, float level) {
    const float azimuth = std::atan2(from.left, std::hypot(from.ahead, from.up));
    const float pan = pi / 4 + azimuth / 2;
    return {{.level = std::min(volume_max, level * std::sin(pan) * game_pan_scale)},
            {.level = std::min(volume_max, level * std::cos(pan) * game_pan_scale)}};
}
} // namespace

SoundDirection sound_direction(const SoundSource &source, const Listener &listener) {
    const Offset offset = offset_to(source, listener);
    const float distance = offset.distance();
    if (distance < 1)
        return {};
    const float bearing = std::atan2(-offset.x, offset.z) - static_cast<float>(listener.yaw) * radians_per_angle_unit;
    const float level_part = offset.across() / distance;
    const float sure = std::min(distance / near_distance, 1.0f);
    return {.left = std::sin(bearing) * level_part * sure,
            .ahead = std::cos(bearing) * level_part * sure + (1 - sure),
            .up = -offset.y / distance * sure};
}

SpatialTarget spatial_target(PositionalMode mode, const SoundSource &source, const Listener &listener) {
    const SoundDirection from = sound_direction(source, listener);
    const float level = level_at(source, offset_to(source, listener).distance());
    SpatialTarget target =
        mode == PositionalMode::speakers ? speakers_target(from, level) : headphones_target(from, level);
    target.rear = rear_depth * std::max(0.0f, -from.ahead);
    return target;
}
} // namespace kf
