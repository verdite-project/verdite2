#ifndef KF_RUNTIME_WATER_FIELD_H
#define KF_RUNTIME_WATER_FIELD_H
// The slow swell of the map's water: which of its corners rise and fall, and how far. A corner moves
// only with water all round it. One on the water's rim, or where any other face of the map has one,
// stays, so nothing pulls away from a shore or a wall. Game thread.

#include <kf/platform/types.h>

#include <array>
#include <cstddef>
#include <functional>
#include <unordered_map>

namespace kf::psx {
using WorldPlace = std::array<int, 3>; // world units, y down

struct MapFace {
    std::array<WorldPlace, 4> corners; // a quad's as (0, 1, 2) and (1, 3, 2)
    unsigned count;                    // 3 or 4
    bool water;
};

class WaterField {
public:
    using Visitor = std::function<void(const MapFace &)>;
    // Works it out again. each_face gives every face of the map to what it is handed; it is run twice.
    void build(const std::function<void(const Visitor &)> &each_face);
    // How far the water's corner at place stands above its rest, seconds into the swell; 0 for one that
    // stays. Near faces are drawn in quarters: the corners that adds go with the middle of the line they halve.
    [[nodiscard]] float rise(const WorldPlace &place, double seconds) const;
    [[nodiscard]] std::size_t swelling() const { return swelling_.size(); }

private:
    struct Across {
        int x, z;
        bool moves;
    };
    // It is the middle of these two: a face's own corner, of itself twice.
    struct Between {
        std::array<Across, 2> ends;
    };
    std::unordered_map<std::uint64_t, Between> swelling_;
};
} // namespace kf::psx

#endif // KF_RUNTIME_WATER_FIELD_H
