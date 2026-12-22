#include "mirror_plane.h"

#include <kf/renderer/constants.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace kf::psx {
namespace {
constexpr float band_height = 16;       // world units
constexpr float level_within = 64;      // corners further apart in height are a waterfall's
constexpr double kept_share = 0.6;      // of the largest, for the last one to stay
constexpr float widest_margin = 160;    // columns either side of the picture, at most

// Of the face, held to the picture's edges.
double area_shown(const DrawFace &face) {
    constexpr std::array<unsigned, 4> quad_outline = {0, 1, 3, 2};
    const auto count = static_cast<unsigned>(face.shape);
    double twice = 0;
    for (unsigned i = 0; i < count; ++i) {
        const Vertex &a = face.vertices[count == 4 ? quad_outline[i] : i];
        const Vertex &b = face.vertices[count == 4 ? quad_outline[(i + 1) % 4] : (i + 1) % 3];
        const auto x = [](const Vertex &v) { return std::clamp(v.x, -widest_margin, render_width + widest_margin); };
        const auto y = [](const Vertex &v) { return std::clamp(v.y, 0.0f, static_cast<float>(render_height)); };
        twice += static_cast<double>(x(a)) * y(b) - static_cast<double>(x(b)) * y(a);
    }
    return std::abs(twice) / 2;
}
} // namespace

void MirrorPlane::add(const DrawFace &face, std::span<const float> heights) {
    if (heights.empty())
        return;
    const auto [lowest, highest] = std::ranges::minmax(heights);
    const float height = std::accumulate(heights.begin(), heights.end(), 0.0f) / static_cast<float>(heights.size());
    const double area = area_shown(face);
    if (highest - lowest > level_within || !(area > 0))
        return;
    Band &band = bands_[static_cast<int>(std::floor(height / band_height))];
    band.area += area;
    band.height_sum += area * static_cast<double>(height);
}

std::optional<float> MirrorPlane::choose() {
    const auto by_area = [](const auto &a, const auto &b) { return a.second.area < b.second.area; };
    const auto largest = std::ranges::max_element(bands_, by_area);
    std::optional<float> out;
    if (largest != bands_.end()) {
        auto chosen = largest;
        if (height_)
            if (const auto last = bands_.find(static_cast<int>(std::floor(*height_ / band_height)));
                last != bands_.end() && last->second.area >= kept_share * largest->second.area)
                chosen = last;
        out = static_cast<float>(chosen->second.height_sum / chosen->second.area);
    }
    height_ = out;
    bands_.clear();
    return out;
}
} // namespace kf::psx
