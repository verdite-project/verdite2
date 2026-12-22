#include <kf/platform/far_cells.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace kf {
namespace {
constexpr int box_side = 2 * FarCells::reach + 1;

// Where (x, z), neither below 0, is in rows of z, side long.
std::size_t place(int x, int z, int side) {
    return static_cast<std::size_t>(z) * static_cast<std::size_t>(side) + static_cast<std::size_t>(x);
}

struct Step {
    int x, z;
};
// Every cell of the box round the eye, each after those nearer the eye on either axis.
std::vector<Step> outward() {
    std::vector<Step> out;
    for (int z = -FarCells::reach; z <= FarCells::reach; ++z)
        for (int x = -FarCells::reach; x <= FarCells::reach; ++x)
            out.push_back({x, z});
    std::ranges::stable_sort(out, {}, [](Step s) { return std::abs(s.x) + std::abs(s.z); });
    return out;
}

int toward_eye(int offset) { return offset > 0 ? -1 : offset < 0 ? 1 : 0; }

// Whether the middle of the cell at (x, z) from the eye is in the widened cone, or half in.
bool in_cone(const ViewCone &cone, const FarView &view, float x, float z) {
    const float depth = x * cone.forward_x + z * cone.forward_z;
    const float across = std::abs(x * cone.forward_z - z * cone.forward_x);
    // Looking down, the game's cone is shorter; so is the longer one.
    const float far = cone.far_depth * std::max(1.0f, view.far_cells / FarCells::game_far_cells);
    const float slope = (cone.far_half - cone.near_half) / std::max(cone.far_depth - cone.near_depth, 1.0f);
    const float half = view.widening * (cone.near_half + (depth - cone.near_depth) * slope);
    return depth >= cone.near_depth && depth <= far + 0.5f && across <= half + 1;
}

// Whether the water shows the cell whose middle is at (x, z) from the eye: the cone, wider at a pitch.
bool in_mirror(const ViewCone &cone, const FarView &view, float x, float z) {
    if (view.mirror_slope <= 0)
        return false;
    if (std::isinf(view.mirror_slope) || in_cone(cone, view, x, z))
        return true;
    const float depth = x * cone.forward_x + z * cone.forward_z;
    const float across = std::abs(x * cone.forward_z - z * cone.forward_x);
    return depth >= cone.near_depth && across <= cone.near_half + (depth - cone.near_depth) * view.mirror_slope + 1;
}

u8 near_bits(int x, int z) {
    if (std::abs(x) > 1 || std::abs(z) > 1)
        return 0;
    return x == 0 || z == 0 ? FarCells::near_clipped | FarCells::near_prepare : FarCells::near_clipped;
}

// The layers of a cell the flood reaches: those lit in the cells before it, nearer the eye, that stand here.
u8 flooded(u8 before, const CellLayers &cell, u8 eye_layer) {
    const u8 here = before & cell.standing & FarCells::both_layers;
    return (here & eye_layer) && cell.see_through ? FarCells::both_layers : here;
}

// The layers lit in each cell of the box.
class Flood {
public:
    u8 &at(int x, int z) { return lit_[place(x + FarCells::reach, z + FarCells::reach, box_side)]; }
    u8 before(Step step) {
        const int x = step.x + toward_eye(step.x), z = step.z + toward_eye(step.z);
        return at(x, step.z) | at(step.x, z) | at(x, z);
    }

private:
    std::array<u8, std::size_t{box_side} * box_side> lit_{};
};
} // namespace

float mirror_slope_for(float pitch_sine, float half_width, float half_height) {
    // A corner's ray goes (half_width, half_height, 1); pitched, this far ahead over the ground.
    constexpr float reaches_behind = 0.2f, to_spare = 1.1f; // for the ripples' bend
    const float sine = std::min(std::abs(pitch_sine), 1.0f);
    const float ahead = std::sqrt(1 - sine * sine) - to_spare * half_height * sine;
    return ahead < reaches_behind ? std::numeric_limits<float>::infinity() : half_width / ahead;
}

void CellSet::clear() {
    for (const FarCell &cell : cells_)
        found_[place(cell.x, cell.z, map_side)] = 0;
    cells_.clear();
}

void CellSet::add(FarCell cell) {
    found_[place(cell.x, cell.z, map_side)] = cell.mask;
    cells_.push_back(cell);
}

u8 CellSet::mask_at(int x, int z) const {
    return x >= 0 && x < map_side && z >= 0 && z < map_side ? found_[place(x, z, map_side)] : u8{0};
}

u8 CellSet::mask_around(int x, int z, int radius) const {
    u8 out = 0;
    for (int row = z - radius; row <= z + radius; ++row)
        for (int column = x - radius; column <= x + radius; ++column)
            out |= mask_at(column, row);
    return out;
}

void FarCells::find(const ViewCone &cone, const FarView &view, const Window &window, u8 eye_layer,
                    const std::function<CellLayers(int x, int z)> &layers) {
    shown_.clear();
    turned_.clear();
    const bool wider = view.widening > 1 || view.far_cells > game_far_cells;
    if (!wider && !view.turns && view.mirror_slope <= 0)
        return;

    static const std::vector<Step> order = outward();
    const int eye_x = static_cast<int>(std::floor(cone.eye_x)), eye_z = static_cast<int>(std::floor(cone.eye_z));
    const float furthest = std::max(view.far_cells, game_far_cells) + 0.5f;
    // around: as if the view looked every way at once.
    Flood lit, around;
    for (const Step &step : order) {
        const int x = eye_x + step.x, z = eye_z + step.z;
        if (x < 0 || x >= map_side || z < 0 || z >= map_side)
            continue;
        const int column = x - window.first_x, row = z - window.first_z;
        const bool in_window = column >= 0 && column < window_side && row >= 0 && row < window_side;
        const u8 game = in_window ? window.masks[place(column, row, window_side)] : u8{0};
        const float from_x = static_cast<float>(x) + 0.5f - cone.eye_x, from_z = static_cast<float>(z) + 0.5f - cone.eye_z;
        const CellLayers cell = layers(x, z);
        u8 &here = lit.at(step.x, step.z);
        here = game & both_layers;
        // What the game's cone holds and its flood left dark is behind a wall.
        if (wider && !here && !(game & in_view) && in_cone(cone, view, from_x, from_z)) {
            here = flooded(lit.before(step), cell, eye_layer);
            if (here)
                shown_.add({static_cast<u8>(x), static_cast<u8>(z), static_cast<u8>(here | near_bits(step.x, step.z))});
        }
        if (std::hypot(from_x, from_z) > furthest)
            continue;
        u8 reached = here;
        if (view.turns)
            around.at(step.x, step.z) = reached |= flooded(around.before(step), cell, eye_layer);
        if (in_mirror(cone, view, from_x, from_z))
            reached |= cell.standing & eye_layer;
        if (const u8 more = reached & static_cast<u8>(~here))
            turned_.add({static_cast<u8>(x), static_cast<u8>(z), static_cast<u8>(more | near_bits(step.x, step.z))});
    }
}
} // namespace kf
