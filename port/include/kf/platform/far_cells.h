#ifndef KF_PLATFORM_FAR_CELLS_H
#define KF_PLATFORM_FAR_CELLS_H
// The map cells the game does not draw but a wider or further view shows. The game lights a
// 24 by 24 window of cells: a cone on the floor, then a flood from the eye that walls stop. The
// window is left as the game made it, for its own logic; the flood is carried on outside the cone.
// Game thread.

#include <kf/platform/types.h>

#include <array>
#include <functional>
#include <span>
#include <vector>

namespace kf {
// The view over the map, in cells. The cone's half widths are of its near and far ends.
struct ViewCone {
    float eye_x, eye_z;
    float forward_x, forward_z; // unit length
    float near_depth, far_depth;
    float near_half, far_half;
};

struct FarView {
    float widening = 1;   // of the cone, by the picture's extra width
    float far_cells = 0;  // looking level, the furthest cell drawn; the game's own if less
    // The view may turn any way before the cells are found again: those it can turn to are found too.
    bool turns = false;
    // Water in the view mirrors the world. Its image is seen from below, over the walls that hide a
    // cell from the eye: every cell of the eye's layer ahead is found, out to a side by this much
    // for each cell ahead if that is more than the view's own. Infinite: every way. 0: no water.
    float mirror_slope = 0;
};
// FarView::mirror_slope for a view pitched by this sine, half_width and half_height over the
// projection's distance to its sides and its top.
[[nodiscard]] float mirror_slope_for(float pitch_sine, float half_width, float half_height);

// What stands in a cell, a bit a layer (1 and 2).
struct CellLayers {
    u8 standing;      // has something to draw
    bool see_through; // the eye's layer opens onto the other
};

struct FarCell {
    u8 x, z;
    u8 mask; // layers, and the near bits of the game's window
};

// Map cells and their masks, no cell twice.
class CellSet {
public:
    static constexpr int map_side = 80;
    static constexpr std::size_t map_cells = std::size_t{map_side} * map_side;
    void clear();
    void add(FarCell cell);
    std::span<const FarCell> cells() const { return cells_; }
    // The cell's mask, 0 for one that is not here.
    u8 mask_at(int x, int z) const;
    // The masks of the cells within radius, as the game's own query adds them.
    u8 mask_around(int x, int z, int radius) const;

private:
    std::vector<FarCell> cells_;
    std::array<u8, map_cells> found_{};
};

class FarCells {
public:
    static constexpr int map_side = CellSet::map_side, window_side = 24;
    static constexpr float game_far_cells = 10.5f;
    // The model's place from the eye is 16-bit: further cells would wrap.
    static constexpr int reach = 15;
    static constexpr u8 both_layers = 3, in_view = 0x20, near_prepare = 0x40, near_clipped = 0x80;

    struct Window {
        std::span<const u8, window_side * window_side> masks; // rows of z
        int first_x, first_z;                                 // the map cell of the first mask
    };

    // Finds the cells for this view. eye_layer: the layer bit the eye is in.
    void find(const ViewCone &cone, const FarView &view, const Window &window, u8 eye_layer,
              const std::function<CellLayers(int x, int z)> &layers);
    // What the view shows beside the game's window.
    const CellSet &shown() const { return shown_; }
    // What it does not, but can turn to, or shows in the water.
    const CellSet &turned() const { return turned_; }

private:
    CellSet shown_, turned_;
};
} // namespace kf

#endif // KF_PLATFORM_FAR_CELLS_H
