#include <kf/platform/far_cells.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace kf {
namespace {
constexpr int box_side = 2 * FarCells::reach + 1;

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

u8 near_bits(int x, int z) {
    if (std::abs(x) > 1 || std::abs(z) > 1)
        return 0;
    return x == 0 || z == 0 ? FarCells::near_clipped | FarCells::near_prepare : FarCells::near_clipped;
}
} // namespace

void FarCells::find(const ViewCone &cone, const FarView &view, const Window &window, u8 eye_layer,
                    const std::function<CellLayers(int x, int z)> &layers) {
    for (const FarCell &cell : cells_)
        found_[static_cast<std::size_t>(cell.z * map_side + cell.x)] = 0;
    cells_.clear();
    if (view.widening <= 1 && view.far_cells <= game_far_cells)
        return;

    static const std::vector<Step> order = outward();
    const int eye_x = static_cast<int>(std::floor(cone.eye_x)), eye_z = static_cast<int>(std::floor(cone.eye_z));
    std::array<u8, box_side * box_side> lit{};
    const auto at = [&](int x, int z) -> u8 & {
        return lit[static_cast<std::size_t>((z + reach) * box_side + x + reach)];
    };
    for (const Step &step : order) {
        const int x = eye_x + step.x, z = eye_z + step.z;
        if (x < 0 || x >= map_side || z < 0 || z >= map_side)
            continue;
        const int column = x - window.first_x, row = z - window.first_z;
        const bool in_window = column >= 0 && column < window_side && row >= 0 && row < window_side;
        const u8 game = in_window ? window.masks[static_cast<std::size_t>(row * window_side + column)] : u8{0};
        u8 &here = at(step.x, step.z);
        here = game & both_layers;
        // What the game's cone holds and its flood left dark is behind a wall.
        if (here || (game & in_view) || !in_cone(cone, view, static_cast<float>(x) + 0.5f - cone.eye_x, static_cast<float>(z) + 0.5f - cone.eye_z))
            continue;
        const int back_x = toward_eye(step.x), back_z = toward_eye(step.z);
        const u8 before = at(step.x + back_x, step.z) | at(step.x, step.z + back_z) | at(step.x + back_x, step.z + back_z);
        const CellLayers cell = layers(x, z);
        here = before & cell.standing & both_layers;
        if ((here & eye_layer) && cell.see_through)
            here = both_layers;
        if (!here)
            continue;
        const u8 mask = static_cast<u8>(here | near_bits(step.x, step.z));
        found_[static_cast<std::size_t>(z * map_side + x)] = mask;
        cells_.push_back({static_cast<u8>(x), static_cast<u8>(z), mask});
    }
}

u8 FarCells::mask_at(int x, int z) const {
    return x >= 0 && x < map_side && z >= 0 && z < map_side ? found_[static_cast<std::size_t>(z * map_side + x)] : u8{0};
}

u8 FarCells::mask_around(int x, int z, int radius) const {
    u8 out = 0;
    for (int row = z - radius; row <= z + radius; ++row)
        for (int column = x - radius; column <= x + radius; ++column)
            out |= mask_at(column, row);
    return out;
}
} // namespace kf
