#include "water_field.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

namespace kf::psx {
namespace {
// main's swell (its patches/Waves.cs), as judged there.
constexpr double height = 338;   // at a crest, world units
constexpr double length = 6114;  // of the longest wave
struct Wave {
    double x, z;      // its heading
    double length;    // shares of the above
    double height;
};
constexpr std::array<Wave, 3> waves = {{{0.87, 0.50, 1, 0.5}, {-0.34, 0.94, 0.71, 0.3}, {0.60, -0.80, 0.53, 0.2}}};

double rise_at(int x, int z, double seconds) {
    double sum = 0;
    for (const Wave &wave : waves) {
        constexpr double turn = 2 * std::numbers::pi;
        const double span = length * wave.length;
        const double period = 7 * std::sqrt(span / 12000); // as deep water's: by the root of the length
        sum += height * wave.height * std::sin(turn / span * (wave.x * x + wave.z * z) - turn / period * seconds);
    }
    return sum;
}

// A place as one number: the map is 163,840 units square, heights are 16-bit.
std::uint64_t key(const WorldPlace &place) {
    constexpr std::uint64_t mask = (std::uint64_t{1} << 21) - 1;
    constexpr int middle = 1 << 20;
    const auto part = [](int value) { return static_cast<std::uint64_t>(value + middle) & mask; };
    return part(place[0]) << 42 | part(place[1]) << 21 | part(place[2]);
}

using Line = std::pair<unsigned, unsigned>; // between two of a face's corners
constexpr std::array<Line, 4> quad_edges = {{{0, 1}, {1, 3}, {3, 2}, {2, 0}}};
constexpr std::array<Line, 3> triangle_edges = {{{0, 1}, {1, 2}, {2, 0}}};
std::span<const Line> edges_of(const MapFace &face) {
    return face.count == 4 ? std::span<const Line>(quad_edges) : std::span<const Line>(triangle_edges);
}

// The whole places the middle of a line may have been rounded to.
std::vector<WorldPlace> middles(const WorldPlace &a, const WorldPlace &b) {
    std::vector<WorldPlace> out = {{}};
    for (std::size_t axis = 0; axis < 3; ++axis) {
        const int sum = a[axis] + b[axis];
        const std::size_t so_far = out.size();
        for (std::size_t i = 0; i < so_far; ++i) {
            out[i][axis] = sum >> 1;
            if (sum % 2 != 0) {
                out.push_back(out[i]);
                out.back()[axis] = (sum >> 1) + 1;
            }
        }
    }
    return out;
}

// Each corner's place, and whether it is on the rim: at an end of an edge that one face has.
std::unordered_map<std::uint64_t, bool> rim_of(std::span<const MapFace> water) {
    std::unordered_map<std::uint64_t, bool> out;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> edges;
    for (const MapFace &face : water)
        for (const auto &[from, to] : edges_of(face)) {
            const std::uint64_t a = key(face.corners[from]), b = key(face.corners[to]);
            edges.emplace_back(std::min(a, b), std::max(a, b));
            out.emplace(a, false);
        }
    std::ranges::sort(edges);
    for (auto edge = edges.begin(); edge != edges.end();) {
        const auto next = std::upper_bound(edge, edges.end(), *edge);
        if (next - edge == 1)
            out[edge->first] = out[edge->second] = true;
        edge = next;
    }
    return out;
}
} // namespace

void WaterField::build(const std::function<void(const Visitor &)> &each_face) {
    std::vector<MapFace> water;
    each_face([&](const MapFace &face) {
        if (face.water)
            water.push_back(face);
    });
    swelling_.clear();
    if (water.empty())
        return;
    std::unordered_map<std::uint64_t, bool> stays = rim_of(water);
    each_face([&](const MapFace &face) {
        if (face.water)
            return;
        for (unsigned i = 0; i < face.count; ++i)
            if (const auto corner = stays.find(key(face.corners[i])); corner != stays.end())
                corner->second = true;
    });

    const auto across = [&](const WorldPlace &place) { return Across{place[0], place[2], !stays.at(key(place))}; };
    for (const MapFace &face : water)
        for (unsigned i = 0; i < face.count; ++i)
            if (const Across at = across(face.corners[i]); at.moves)
                swelling_.emplace(key(face.corners[i]), Between{{at, at}});
    for (const MapFace &face : water) {
        const auto halve = [&](unsigned from, unsigned to) {
            const Between ends{{across(face.corners[from]), across(face.corners[to])}};
            if (!ends.ends[0].moves && !ends.ends[1].moves)
                return;
            for (const WorldPlace &middle : middles(face.corners[from], face.corners[to]))
                swelling_.emplace(key(middle), ends);
        };
        for (const auto &[from, to] : edges_of(face))
            halve(from, to);
        if (face.count == 4)
            halve(0, 3);
    }
}

float WaterField::rise(const WorldPlace &place, double seconds) const {
    const auto found = swelling_.find(key(place));
    if (found == swelling_.end())
        return 0;
    double sum = 0;
    for (const Across &end : found->second.ends)
        if (end.moves)
            sum += rise_at(end.x, end.z, seconds);
    return static_cast<float>(sum / 2);
}
} // namespace kf::psx
