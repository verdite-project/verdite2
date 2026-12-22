#ifndef KF_PLATFORM_AREA_PLAN_H
#define KF_PLATFORM_AREA_PLAN_H

// An area's floor plan, as the game holds it: 80 x 80 tiles of two layers, each
// with the model standing there and its floor's height. And what can be seen
// from a tile of it. No game or host calls, so it tests on its own.

#include <kf/platform/types.h>

#include <array>
#include <bitset>
#include <optional>
#include <span>

namespace kf {
struct PlanTile {
    int x, z; // a tile is 2048 of the world's units; z grows up the page of a map
};
constexpr int plan_tile_units = 2048;
constexpr int plan_tile_of(int world) { return world >> 11; }

struct PlanCell {
    u8 model;     // from 240 up, nothing is drawn
    u8 elevation; // the floor is at y = -elevation * 128
};

class AreaPlan {
public:
    static constexpr int side = 80, layers = 2; // the lower layer first
    static constexpr std::size_t tiles = std::size_t{side} * side;
    using Cells = std::array<PlanCell, tiles * layers>; // rows of z, then x, then the layer

    // True when it differs from what was held.
    bool read(const Cells &cells);
    // False for the cleared plan between areas, whose every cell counts as drawn at one height.
    bool ready() const { return ready_; }
    bool drawn(PlanTile tile, int layer) const;
    // The layer whose floor is nearest y, of those drawn at the tile; nothing where none is.
    std::optional<int> layer_nearest(PlanTile tile, int y) const;

    struct Box {
        int x0, z0, x1, z1; // the tiles at its corners
    };
    // Where the layer has anything; nothing when it is empty.
    std::optional<Box> extent(int layer) const { return extents_.at(static_cast<std::size_t>(layer)); }

    // The largest rectangle of drawn tiles around the tile, which the walls stop on
    // four sides: what a person would call the room. Its centre, and its short side.
    struct Room {
        float x, z; // 0.5 is the middle of tile 0
        int short_side;
    };
    std::optional<Room> room_around(PlanTile tile, int layer) const;

private:
    const PlanCell &cell(PlanTile tile, int layer) const;
    bool column_drawn(int x, int z0, int z1, int layer) const;
    Cells cells_{};
    std::array<std::optional<Box>, layers> extents_;
    bool ready_ = false;
};

// Which tiles a tile has a clear line to, on each layer, for as far as the game's
// view goes. The game's own window of visible tiles spreads light behind walls (it
// only decides what to draw), so a tile counts as seen only when both agree.
// Symmetric shadow casting: a tile with nothing drawn is a wall, and is itself seen.
class PlanSight {
public:
    static constexpr int reach = 26; // the game's window, wherever the eye is in it
    void cast(const AreaPlan &plan, PlanTile from);
    bool sees(PlanTile tile, int layer) const;

private:
    struct Octant {
        int xx, xy, yx, yy;
    };
    struct Slopes {
        double start, end;
    };
    void cast_octant(const AreaPlan &plan, int layer, const Octant &octant, int first_row, Slopes slopes);
    PlanTile from_{};
    std::array<std::bitset<AreaPlan::tiles>, AreaPlan::layers> seen_;
};
} // namespace kf

#endif // KF_PLATFORM_AREA_PLAN_H
