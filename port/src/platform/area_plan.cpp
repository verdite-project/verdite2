#include <kf/platform/area_plan.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace kf {
namespace {
constexpr u8 first_not_drawn = 240;
constexpr bool on_plan(PlanTile tile) {
    return tile.x >= 0 && tile.z >= 0 && tile.x < AreaPlan::side && tile.z < AreaPlan::side;
}
constexpr std::size_t index_of(PlanTile tile) {
    return static_cast<std::size_t>(tile.z) * AreaPlan::side + static_cast<std::size_t>(tile.x);
}
void grow(std::optional<AreaPlan::Box> &box, int x, int z) {
    if (!box)
        box = AreaPlan::Box{x, z, x, z};
    box = AreaPlan::Box{std::min(box->x0, x), std::min(box->z0, z), std::max(box->x1, x), std::max(box->z1, z)};
}
} // namespace

const PlanCell &AreaPlan::cell(PlanTile tile, int layer) const {
    return cells_.at(index_of(tile) * layers + static_cast<std::size_t>(layer));
}

bool AreaPlan::read(const Cells &cells) {
    static_assert(sizeof(PlanCell) == 2);
    if (std::memcmp(cells_.data(), cells.data(), sizeof cells) == 0)
        return false;
    cells_ = cells;
    extents_ = {};
    std::size_t drawn_cells = 0;
    int lowest = 255, highest = 0;
    for (int layer = 0; layer < layers; ++layer)
        for (int z = 0; z < side; ++z)
            for (int x = 0; x < side; ++x) {
                if (!drawn({x, z}, layer))
                    continue;
                ++drawn_cells;
                const int elevation = cell({x, z}, layer).elevation;
                lowest = std::min(lowest, elevation);
                highest = std::max(highest, elevation);
                grow(extents_.at(static_cast<std::size_t>(layer)), x, z);
            }
    ready_ = drawn_cells > 0 && drawn_cells < cells.size() && lowest != highest;
    return true;
}

bool AreaPlan::drawn(PlanTile tile, int layer) const {
    return on_plan(tile) && cell(tile, layer).model < first_not_drawn;
}

std::optional<int> AreaPlan::layer_nearest(PlanTile tile, int y) const {
    std::optional<int> nearest;
    int least = 0;
    for (int layer = 0; layer < layers; ++layer) {
        if (!drawn(tile, layer))
            continue;
        const int away = std::abs(y + cell(tile, layer).elevation * 128);
        if (!nearest || away < least) {
            nearest = layer;
            least = away;
        }
    }
    return nearest;
}

bool AreaPlan::column_drawn(int x, int z0, int z1, int layer) const {
    for (int z = z0; z <= z1; ++z)
        if (!drawn({x, z}, layer))
            return false;
    return true;
}

std::optional<AreaPlan::Room> AreaPlan::room_around(PlanTile tile, int layer) const {
    if (!drawn(tile, layer))
        return std::nullopt;
    std::optional<Room> best;
    int best_area = 0;
    float best_away = 0;
    // Every run of rows through the tile, as wide as it stays drawn.
    for (int z0 = tile.z; drawn({tile.x, z0}, layer); --z0)
        for (int z1 = tile.z; drawn({tile.x, z1}, layer); ++z1) {
            int x0 = tile.x, x1 = tile.x;
            while (column_drawn(x0 - 1, z0, z1, layer))
                --x0;
            while (column_drawn(x1 + 1, z0, z1, layer))
                ++x1;
            const int width = x1 - x0 + 1, depth = z1 - z0 + 1;
            const Room room{static_cast<float>(x0 + x1 + 1) / 2, static_cast<float>(z0 + z1 + 1) / 2,
                            std::min(width, depth)};
            const float dx = room.x - static_cast<float>(tile.x) - 0.5f,
                        dz = room.z - static_cast<float>(tile.z) - 0.5f;
            const float away = dx * dx + dz * dz;
            if (width * depth < best_area || (width * depth == best_area && away >= best_away))
                continue;
            best = room;
            best_area = width * depth;
            best_away = away;
        }
    return best;
}

void PlanSight::cast(const AreaPlan &plan, PlanTile from) {
    constexpr std::array<Octant, 8> octants = {{{1, 0, 0, 1},
                                                {0, 1, 1, 0},
                                                {0, -1, 1, 0},
                                                {-1, 0, 0, 1},
                                                {-1, 0, 0, -1},
                                                {0, -1, -1, 0},
                                                {0, 1, -1, 0},
                                                {1, 0, 0, -1}}};
    from_ = from;
    for (int layer = 0; layer < AreaPlan::layers; ++layer) {
        auto &seen = seen_.at(static_cast<std::size_t>(layer));
        seen.reset();
        if (!on_plan(from))
            continue;
        seen.set(index_of(from));
        for (const Octant &octant : octants)
            cast_octant(plan, layer, octant, 1, {1.0, 0.0});
    }
}

// Row by row outward, holding the slopes still open; where a wall breaks them, the
// part before it is followed on its own and the row goes on after it.
void PlanSight::cast_octant(const AreaPlan &plan, int layer, const Octant &octant, int first_row, Slopes slopes) {
    if (slopes.start < slopes.end)
        return;
    auto &seen = seen_.at(static_cast<std::size_t>(layer));
    double after_wall = 0;
    bool in_wall = false;
    for (int row = first_row; row <= reach && !in_wall; ++row)
        for (int column = -row; column <= 0; ++column) {
            const double left = (column - 0.5) / (-row + 0.5), right = (column + 0.5) / (-row - 0.5);
            if (slopes.start < right)
                continue;
            if (slopes.end > left)
                break;
            const PlanTile tile{from_.x + column * octant.xx - row * octant.xy,
                                from_.z + column * octant.yx - row * octant.yy};
            if (on_plan(tile))
                seen.set(index_of(tile));
            const bool wall = !plan.drawn(tile, layer);
            if (in_wall && wall) {
                after_wall = right;
            } else if (in_wall) {
                in_wall = false;
                slopes.start = after_wall;
            } else if (wall) {
                in_wall = true;
                cast_octant(plan, layer, octant, row + 1, {slopes.start, left});
                after_wall = right;
            }
        }
}

bool PlanSight::sees(PlanTile tile, int layer) const {
    return on_plan(tile) && seen_.at(static_cast<std::size_t>(layer)).test(index_of(tile));
}
} // namespace kf
