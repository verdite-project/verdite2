// The map's faces as they stand in the world (kf_game_each_map_face), read from the cells and
// models GAME draws them from. Compiled into GAME like an original unit; changes nothing.
#include <kf/psx/libc.h>
#include <kf/platform/game_hooks.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/callback.h>
#include <kf/game/graphics.h>
#include <kf/game/map_cell.h>
#include <kf/game/player.h>
#include <kf/game/tmd.h>
#include <kf/game/tmd_packets.h>
#include <psyq/sdk.h>

namespace map_faces {
constexpr int empty_model = 240; // this and above: nothing is drawn
constexpr u32 most_vertices = 8192, most_primitives = 4096;

const TmdHeader *models() { return scene_display_sys.tmd_state.slots[TMD_SLOT_MAP]; }

// How many of the models are there: fewer while an area is still being read.
u32 model_count() {
    const TmdHeader *const asset = models();
    if (!asset)
        return 0;
    const bool arriving = asset_status.transition_active == TRUE && asset_status.tmd_object_limit_active;
    return arriving && asset->flags < asset->object_count ? asset->flags : asset->object_count;
}

struct Model {
    const u8 *vertices, *primitives;
    u32 vertex_count, primitive_count;
};

bool find_model(u32 index, Model *out) {
    if (index >= empty_model || index >= model_count())
        return false;
    const u8 *const sections = reinterpret_cast<const u8 *>(models()) + TMD_HEADER_BYTES;
    const TmdObject &object = reinterpret_cast<const TmdObject *>(sections)[index];
    *out = {sections + object.vertex_offset, sections + object.primitive_offset, object.vertex_count, object.primitive_count};
    return out->vertex_count <= most_vertices && out->primitive_count <= most_primitives;
}

template <typename Value> Value read(const u8 *from) {
    Value out;
    memcpy(&out, from, sizeof out);
    return out;
}

struct Place {
    int x, y, z, turns;
};

// As render_map_cell_layers places a tile's model.
Place place_of(int x, int z, const MapCellShape &shape) {
    return {x * MAP_CELL_SIZE + MAP_CELL_SIZE / 2, -(shape.elevation << MAP_CELL_ELEVATION_SHIFT),
            z * MAP_CELL_SIZE + MAP_CELL_SIZE / 2, shape.quarter_turns & MAP_CELL_QUARTER_TURN_MASK};
}

void put_corner(const Place &place, const SVECTOR &at, int (&out)[3]) {
    const int x = place.turns == 0 ? at.vx : place.turns == 1 ? at.vz : place.turns == 2 ? -at.vx : -at.vz;
    const int z = place.turns == 0 ? at.vz : place.turns == 1 ? -at.vx : place.turns == 2 ? -at.vz : at.vx;
    out[0] = place.x + x;
    out[1] = place.y + at.vy;
    out[2] = place.z + z;
}

// The textured face at primitive as it stands at place. False for another kind.
bool find_face(const Model &model, const u8 *primitive, const Place &place, KfMapFace *out) {
    const u32 mode = read<u32>(primitive) >> 24;
    const u32 kind = mode & TMD_MODE_MASK;
    if (kind != TMD_MODE_FT4 && kind != TMD_MODE_FT3)
        return false;
    out->count = kind == TMD_MODE_FT4 ? 4 : 3;
    out->see_through = (mode & TMD_MODE_SEMI_TRANSPARENT) != 0;
    out->clut = read<u16>(primitive + 6);
    out->tpage = read<u16>(primitive + 10);
    // The texture's words, a normal, then each vertex's offset in bytes.
    const u8 *const offsets = primitive + sizeof(u32) * (1 + out->count) + sizeof(u16);
    for (u32 i = 0; i < out->count; ++i) {
        const u8 *const uv = primitive + sizeof(u32) * (1 + i);
        out->uv[i][0] = uv[0];
        out->uv[i][1] = uv[1];
        const u32 offset = read<u16>(offsets + sizeof(u16) * i);
        if (offset / sizeof(SVECTOR) >= model.vertex_count)
            return false;
        put_corner(place, read<SVECTOR>(model.vertices + offset), out->corners[i]);
    }
    return true;
}
} // namespace map_faces
} // namespace kf_game

using namespace kf_game;
using namespace kf_game::map_faces;

extern "C" unsigned long long kf_game_map_stamp(void) {
    if (!models())
        return 0;
    constexpr unsigned long long prime = 0x100000001b3;
    unsigned long long stamp = 0xcbf29ce484222325;
    const auto mix = [&stamp](unsigned long long value) { stamp = (stamp ^ value) * prime; };
    mix(reinterpret_cast<unsigned long long>(models()));
    mix(model_count());
    for (const auto &row : pl_ext_7540.map_cells)
        for (const auto &cell : row)
            for (const MapCellShape &shape : cell.layer) {
                // What an empty cell's other bytes say, footprints among them, draws nothing.
                const bool empty = shape.object_index >= empty_model;
                mix(empty ? empty_model
                          : shape.object_index | shape.elevation << 8 |
                                (shape.quarter_turns & MAP_CELL_QUARTER_TURN_MASK) << 16);
            }
    return stamp | 1;
}

extern "C" void kf_game_each_map_face(void (*visit)(const KfMapFace *face, void *context), void *context) {
    for (int z = 0; z < MAP_WORLD_GRID_SIDE; ++z)
        for (int x = 0; x < MAP_WORLD_GRID_SIDE; ++x)
            for (const MapCellShape &shape : pl_ext_7540.map_cells[z][x].layer) {
                Model model;
                if (!find_model(shape.object_index, &model))
                    continue;
                const u8 *primitive = model.primitives;
                for (u32 i = 0; i < model.primitive_count; ++i) {
                    KfMapFace face;
                    if (find_face(model, primitive, place_of(x, z, shape), &face))
                        visit(&face, context);
                    primitive += sizeof(u32) * (primitive[1] + 1);
                }
            }
}
