#include "effect_lights.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace kf::psx {
namespace {
// main's, as judged there (its ProjectileLights). World units and seconds.
constexpr float light_radius = 5120, light_strength = 1.5f;
constexpr float merge_within = 2048, follow_within = 4096;
constexpr double goes_out_over = 0.35;
constexpr double flicker_a_second = 6;
constexpr float flicker_depth = 0.2f;

using Place = std::array<float, 3>;

float dot(const Place &a, const Place &b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

float distance_squared(const Place &a, const Place &b) {
    const Place apart = {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
    return dot(apart, apart);
}

bool one_color(const Place &a, const Place &b) { return dot(a, b) >= 0.95f * std::sqrt(dot(a, a) * dot(b, b)); }

// 0..1, the same for the same step and seed.
float noise(std::int64_t step, int seed) {
    auto x = static_cast<std::uint32_t>(step) * 374761393u + static_cast<std::uint32_t>(seed) * 668265263u;
    x = (x ^ x >> 13) * 1274126177u;
    return static_cast<float>((x ^ x >> 16) & 0xffff) / 65535.0f;
}

// What the flicker leaves of a light.
float flicker(double seconds, int seed) {
    const double at = seconds * flicker_a_second;
    const double step = std::floor(at);
    const auto part = static_cast<float>(at - step);
    const float eased = part * part * (3 - 2 * part);
    const auto whole = static_cast<std::int64_t>(step);
    return 1 - flicker_depth * std::lerp(noise(whole, seed), noise(whole + 1, seed), eased);
}

float left_after(double out_for) {
    const auto left = static_cast<float>(std::max(1 - out_for / goes_out_over, 0.0));
    return left * left;
}

// A trail of several is a little brighter than a lone spark.
float strength_of(float brightness, int count) {
    return light_strength * std::min(1.0f, brightness * 2) * std::min(1.5f, 1 + 0.1f * static_cast<float>(count - 1));
}

Place scaled(const Place &color, float by) { return {color[0] * by, color[1] * by, color[2] * by}; }
} // namespace

Place EffectLights::Cluster::place() const { return scaled(sum, 1.0f / static_cast<float>(count)); }

void EffectLights::seen(const Glow &glow, const Place &place) {
    for (Cluster &cluster : clusters_) {
        if (!one_color(cluster.color, glow.color) || distance_squared(cluster.place(), place) > merge_within * merge_within)
            continue;
        for (std::size_t i = 0; i < place.size(); ++i)
            cluster.sum[i] += place[i];
        cluster.brightness = std::max(cluster.brightness, glow.brightness);
        ++cluster.count;
        return;
    }
    clusters_.push_back({place, glow.color, glow.brightness, 1});
}

void EffectLights::merge_nearest(std::vector<Cluster> &clusters) {
    std::pair<std::size_t, std::size_t> nearest{0, 1};
    float least = INFINITY;
    for (std::size_t a = 0; a < clusters.size(); ++a)
        for (std::size_t b = a + 1; b < clusters.size(); ++b)
            if (const float apart = distance_squared(clusters[a].place(), clusters[b].place()); apart < least) {
                least = apart;
                nearest = {a, b};
            }
    Cluster &into = clusters[nearest.first];
    const Cluster &from = clusters[nearest.second];
    for (std::size_t i = 0; i < into.sum.size(); ++i) {
        into.color[i] = into.color[i] * static_cast<float>(into.count) + from.color[i] * static_cast<float>(from.count);
        into.sum[i] += from.sum[i];
    }
    into.color = scaled(into.color, 1.0f / std::ranges::max(into.color));
    into.brightness = std::max(into.brightness, from.brightness);
    into.count += from.count;
    clusters.erase(clusters.begin() + static_cast<std::ptrdiff_t>(nearest.second));
}

// The light of the picture before that this one is, moved on: the nearest of its colour.
const EffectLights::Light *EffectLights::continued(const Cluster &now, const std::vector<Light> &before) {
    const Light *nearest = nullptr;
    float least = follow_within * follow_within;
    for (const Light &light : before) {
        const float apart = distance_squared(light.place, now.place());
        if (apart > least || !one_color(light.color, now.color))
            continue;
        least = apart;
        nearest = &light;
    }
    return nearest;
}

std::vector<PointLight> EffectLights::finish(double seconds) {
    seconds_ += seconds;
    std::vector<Cluster> clusters = std::exchange(clusters_, {});
    while (clusters.size() > most_point_lights)
        merge_nearest(clusters);

    const std::vector<Light> before = std::exchange(lights_, {});
    std::vector<bool> carried_on(before.size());
    std::vector<PointLight> out;
    const auto show = [&](Light light, const Place &from, std::optional<float> shown_before) {
        light.shown = light.strength * left_after(light.out_for) * flicker(seconds_, light.seed);
        const Place back = {from[0] - light.place[0], from[1] - light.place[1], from[2] - light.place[2]};
        out.push_back({light.place, back, light_radius, scaled(light.color, light.shown),
                       scaled(light.color, shown_before.value_or(light.shown))});
        lights_.push_back(light);
    };
    for (const Cluster &cluster : clusters) {
        const Light *const last = continued(cluster, before);
        // Every light it could be is it: one that went out as it came back is not shown twice.
        for (std::size_t i = 0; i < before.size(); ++i)
            if (one_color(before[i].color, cluster.color) &&
                distance_squared(before[i].place, cluster.place()) <= follow_within * follow_within)
                carried_on[i] = true;
        const Light light{cluster.place(), cluster.color, strength_of(cluster.brightness, cluster.count), 0, 0,
                          last ? last->seed : next_seed_++};
        show(light, last ? last->place : light.place, last ? std::optional(last->shown) : std::nullopt);
    }
    // Those going out take the places the others leave.
    for (std::size_t i = 0; i < before.size() && out.size() < most_point_lights; ++i) {
        Light light = before[i];
        light.out_for += seconds;
        if (!carried_on[i] && light.shown > 0)
            show(light, light.place, light.shown);
    }
    return out;
}

void EffectLights::forget() {
    clusters_.clear();
    lights_.clear();
}
} // namespace kf::psx
