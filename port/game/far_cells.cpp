// The map cells and the models on them that a wide or long view adds to the game's
// (kf/platform/far_cells.h), found by the port from what GAME has. The game's window of cells is only read.
// Compiled into GAME like an original unit.
#include <kf/psx/libc.h>
#include <kf/platform/game_hooks.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/collision_cache.h>
#include <kf/game/graphics.h>
#include <kf/game/map_cell.h>
#include <kf/game/player.h>
#include <kf/game/render_mask.h>
#include <kf/game/resources.h>
#include <kf/lib/math.h>
#include <psyq/sdk.h>

void render_map_cell_layers(s32 x, s32 z, MapLayerMask flags); // render_map_cells.cpp

namespace {
// Beyond this the model's place from the eye, 16-bit, would wrap.
constexpr int reach_cells = 15;

// What stands in a cell, for KfFarView::layers.
int layers_at(int x, int z) {
    const auto *const layers = pl_ext_7540.map_cells[z][x].layer;
    const int eye = render_masks_scan_state.first_layer_byte_offset ? 1 : 0;
    int out = 0;
    for (int i = 0; i < 2; ++i)
        if (layers[i].object_index != MAP_CELL_NO_OBJECT_INDEX)
            out |= 1 << i;
    return layers[eye].lighting_index & MAP_CELL_LAYER_REVEALS_OTHER_LAYER ? out | KF_CELL_SEE_THROUGH : out;
}
} // namespace
} // namespace kf_game

using namespace kf_game;

extern "C" void kf_game_find_far_cells(const short *shape, int sine, int cosine) {
    constexpr float shape_unit = 256, angle_one = FIXED12_ONE, cell_side = 1 << MAP_CELL_POSITION_SHIFT;
    const auto &render = scene_display_sys.render_state;
    const auto &grid = scene_display_sys.render_grid;
    static_assert(sizeof grid.map_cell_layer_masks == KF_VIEW_WINDOW_SIDE * KF_VIEW_WINDOW_SIDE);
    const KfFarView view{
        static_cast<float>(render.view_position.vx) / cell_side,
        static_cast<float>(render.view_position.vz) / cell_side,
        static_cast<float>(-sine) / angle_one,
        static_cast<float>(cosine) / angle_one,
        static_cast<float>(shape[6]) / shape_unit,
        static_cast<float>(shape[3]) / shape_unit,
        static_cast<float>(shape[5] - shape[4]) / 2 / shape_unit,
        static_cast<float>(shape[2] - shape[1]) / 2 / shape_unit,
        static_cast<float>(render.view_matrix.m[2][1]) / angle_one,
        reinterpret_cast<const unsigned char *>(grid.map_cell_layer_masks),
        grid.map_scan_start_x,
        grid.map_scan_start_z,
        static_cast<unsigned char>(render_masks_scan_state.first_layer_byte_offset ? MAP_LAYER_SECOND : MAP_LAYER_FIRST),
        layers_at,
    };
    kf_hook_find_far_cells(&view);
}

namespace {
void draw_cells(int (*cell)(int index, int *x, int *z)) {
    int x = 0, z = 0;
    for (int i = 0;; ++i) {
        const int mask = cell(i, &x, &z);
        if (mask == 0)
            return;
        render_map_cell_layers(x, z, static_cast<MapLayerMask>(mask));
    }
}
} // namespace

extern "C" void kf_game_draw_far_cells(void) {
    draw_cells(kf_hook_far_cell);
    draw_cells(kf_hook_turned_cell);
}

namespace {
bool in_reach(int x, int z) {
    const auto &render = scene_display_sys.render_state;
    const auto near = [](int offset) { return offset >= -reach_cells && offset <= reach_cells; };
    return near(x - render.view_cell_x) && near(z - render.view_cell_z);
}
} // namespace

extern "C" unsigned char kf_game_far_cell_mask(int x, int z, int radius) {
    return in_reach(x, z) ? kf_hook_far_cell_mask(x, z, radius) : 0;
}

extern "C" unsigned char kf_game_turned_cell_mask(int x, int z, int radius) {
    return in_reach(x, z) ? kf_hook_turned_cell_mask(x, z, radius) : 0;
}
