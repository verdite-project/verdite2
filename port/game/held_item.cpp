// The item held up on pickup, as it is drawn: tipped by the player's hands
// (kf/platform/item_turn.h) and held by its middle at the centre of the view
// (main's ItemEye). The game puts the item's origin on the view's axis, and a
// mesh stands on its origin, so it hung below the centre and swung as it spun.
// Only the draw is changed; the object keeps the game's place and angles.
// Compiled into GAME like an original unit.
#include <kf/psx/libc.h>
#include <kf/platform/game_hooks.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/asset.h>
#include <kf/game/graphics.h>
#include <kf/game/map_object.h>
#include <kf/game/pool.h>
#include <kf/game/tmd.h>
#include <kf/lib/math.h>

namespace held_item {
const MapObject *shown;  // null while nothing is held up
s32 centred_q12;         // how far its middle has come to the view's axis
VECTOR drawn_position;

// The middle of the box round the object's vertices, from its origin.
bool mesh_middle(const MapObject &object, u16 asset_index, s32 (&middle)[3]) {
    if (object.asset_clip_selector < ANIMATION_CLIP_STATIC_OBJECT_FIRST)
        return false; // an animated mesh stays where the game puts it
    asset_registry_select(asset_index);
    const u16 index = enum_encode<u16>(object.asset_clip_selector) & ASSET_OBJECT_INDEX_MASK;
    const TmdObject *mesh = tmd_get_object(index);
    if (mesh->vertex_count == 0)
        return false;
    const SVECTOR *vertices = TMD_OBJECT_VERTICES(scene_display_sys.tmd_state.current_asset, mesh);
    s32 lowest[3] = {vertices[0].vx, vertices[0].vy, vertices[0].vz};
    s32 highest[3] = {lowest[0], lowest[1], lowest[2]};
    for (u32 i = 1; i < mesh->vertex_count; ++i) {
        const s32 at[3] = {vertices[i].vx, vertices[i].vy, vertices[i].vz};
        for (int axis = 0; axis < 3; ++axis) {
            lowest[axis] = at[axis] < lowest[axis] ? at[axis] : lowest[axis];
            highest[axis] = at[axis] > highest[axis] ? at[axis] : highest[axis];
        }
    }
    for (int axis = 0; axis < 3; ++axis)
        middle[axis] = (lowest[axis] + highest[axis]) / 2;
    return true;
}

// Moves drawn_position so that the mesh's middle, turned and scaled as
// render_world_model will, is straight ahead of the eye at the origin's distance.
void centre(const s32 (&middle)[3], const struct EulerAngles &rotation, const SVECTOR &scale) {
    MATRIX model;
    VECTOR size;
    matrix_set_rotation_yxz(&rotation, &model);
    size.vx = scale.vx;
    size.vy = scale.vy;
    size.vz = scale.vz;
    ScaleMatrix(&model, &size);
    const MATRIX &view = scene_display_sys.render_state.view_matrix;
    const VECTOR &eye = scene_display_sys.render_state.view_position;
    s32 *const place[3] = {&drawn_position.vx, &drawn_position.vy, &drawn_position.vz};
    const s32 eye_at[3] = {static_cast<s32>(eye.vx), static_cast<s32>(eye.vy), static_cast<s32>(eye.vz)};
    s32 ahead = 0;
    for (int axis = 0; axis < 3; ++axis)
        ahead += (view.m[2][axis] * (static_cast<s32>(*place[axis]) - eye_at[axis])) >> FIXED12_BITS;
    for (int axis = 0; axis < 3; ++axis) {
        const s32 offset = (model.m[axis][0] * middle[0] + model.m[axis][1] * middle[1] + model.m[axis][2] * middle[2]) >>
                           FIXED12_BITS;
        const s32 target = eye_at[axis] + ((view.m[2][axis] * ahead) >> FIXED12_BITS) - offset;
        *place[axis] += ((target - static_cast<s32>(*place[axis])) * centred_q12) >> FIXED12_BITS;
    }
}
} // namespace held_item
} // namespace kf_game

using namespace kf_game;

extern "C" void kf_game_held_item_show(const void *object, int centred_q12) {
    held_item::shown = static_cast<const MapObject *>(object);
    held_item::centred_q12 = centred_q12;
}

extern "C" int kf_game_held_item_pose(const void *object, int asset_index, short *x, short *y, short *z) {
    using namespace held_item;
    if (shown == NULL || object != shown)
        return 0;
    kf_hook_held_item_tip(scene_display_sys.render_state.view_rotation.vy, x, y, z);
    drawn_position = shown->position;
    s32 middle[3];
    if (mesh_middle(*shown, static_cast<u16>(asset_index), middle))
        centre(middle, {*x, *y, *z}, shown->scale);
    return 1;
}

extern "C" const void *kf_game_held_item_position(void) { return &held_item::drawn_position; }
