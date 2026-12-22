#include "card_packets.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <functional>

namespace kf::psx {
namespace {
using Values = std::array<float, sizeof(Vertex) / sizeof(float)>;

Vertex blended(const Vertex &from, const Vertex &to, float share) {
    Values values = std::bit_cast<Values>(from);
    const auto ends = std::bit_cast<Values>(to);
    for (std::size_t i = 0; i < values.size(); ++i)
        values[i] += (ends[i] - values[i]) * share;
    return std::bit_cast<Vertex>(values);
}

// The polygon's part where inside is not negative.
std::vector<Vertex> cut(const std::vector<Vertex> &polygon, const std::function<float(const Vertex &)> &inside) {
    std::vector<Vertex> kept;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Vertex &here = polygon[i], &next = polygon[(i + 1) % polygon.size()];
        const float a = inside(here), b = inside(next);
        if (a >= 0)
            kept.push_back(here);
        if ((a >= 0) != (b >= 0))
            kept.push_back(blended(here, next, a / (a - b)));
    }
    return kept;
}

u8 share(float of_one) { return static_cast<u8>(std::clamp(std::lround(of_one * 255), 1L, 255L)); }
} // namespace

std::vector<DrawFace> cropped(const DrawFace &face, const CropBox &box) {
    std::vector<DrawFace> parts;
    const auto add = [&](std::vector<Vertex> polygon) {
        polygon = cut(polygon, [&](const Vertex &v) { return v.x - box.left; });
        polygon = cut(polygon, [&](const Vertex &v) { return box.right - v.x; });
        polygon = cut(polygon, [&](const Vertex &v) { return v.y - box.top; });
        polygon = cut(polygon, [&](const Vertex &v) { return box.bottom - v.y; });
        for (std::size_t i = 2; i < polygon.size(); ++i) {
            DrawFace part = face;
            part.shape = FaceShape::Triangle;
            part.vertices = {polygon[0], polygon[i - 1], polygon[i], {}};
            parts.push_back(part);
        }
    };
    const auto &v = face.vertices;
    add({v[0], v[1], v[2]});
    if (face.shape == FaceShape::Quad)
        add({v[1], v[3], v[2]});
    return parts;
}

DrawFace with_look(DrawFace face, const CardLook &look) {
    constexpr float flash_red = 0.8f, flash_others = 0.5f;
    const float red = look.brightness * (1 + flash_red * look.red), others = look.brightness * (1 - flash_others * look.red);
    for (Vertex &corner : face.vertices) {
        corner.r *= red;
        corner.g *= others;
        corner.b *= others;
        corner.clear_r *= red;
        corner.clear_g *= others;
        corner.clear_b *= others;
    }
    if (look.opacity < 1) {
        // What the game lays over by half stays half as strong as the rest.
        const float own = face.material.blend == BlendMode::average ? 0.5f : 1.0f;
        face.keep = share(look.opacity * own);
    }
    return face;
}

const CardPackets::Marked *CardPackets::of(const void *packet) const {
    const auto found = std::ranges::find_if(marked_, [packet](const Marked &marked) {
        return !std::less<const void *>{}(packet, marked.first) && std::less<const void *>{}(packet, marked.end);
    });
    return found == marked_.end() ? nullptr : &*found;
}
} // namespace kf::psx
