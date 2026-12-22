// The faces of an effect's model (kf_game_each_effect_face), read from the model GAME draws it
// from. Compiled into GAME like an original unit; changes nothing.
#include <kf/psx/libc.h>
#include <kf/platform/game_hooks.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/graphics.h>
#include <kf/game/pool.h>
#include <kf/game/render_types.h>
#include <kf/game/tmd.h>
#include <kf/game/tmd_packets.h>
#include <psyq/sdk.h>

namespace effect_faces {
constexpr int first_effect_model = 40; // render_scene.cpp's EFFECT_MODEL_REGISTRY_BASE
constexpr u32 most_primitives = 4096;
constexpr u32 page_blend_bits = 3u << 5;

template <typename Value> Value read(const u8 *from) {
    Value out;
    memcpy(&out, from, sizeof out);
    return out;
}

// The object render_world_model draws of the model for this clip.
u32 object_of(u8 clip) {
    return clip < static_cast<u8>(ANIMATION_CLIP_STATIC_OBJECT_FIRST) ? 0 : clip & ASSET_OBJECT_INDEX_MASK;
}

// The textured face at primitive, drawn in this mode. False for another kind.
bool find_face(const u8 *primitive, u8 render_mode, KfEffectFace *out) {
    const u32 mode = read<u32>(primitive) >> 24;
    const u32 kind = mode & TMD_MODE_MASK;
    if (kind != TMD_MODE_FT4 && kind != TMD_MODE_GT4 && kind != TMD_MODE_FT3 && kind != TMD_MODE_GT3)
        return false;
    out->count = kind == TMD_MODE_FT4 || kind == TMD_MODE_GT4 ? 4 : 3;
    out->see_through = (mode & TMD_MODE_SEMI_TRANSPARENT) != 0;
    out->clut = read<u16>(primitive + 6);
    out->tpage = read<u16>(primitive + 10);
    if (render_mode <= static_cast<u8>(RENDER_QUEUE_BLEND_ADD_QUARTER)) { // render_enqueue_blended_tmd's
        out->see_through = true;
        out->tpage = static_cast<u16>((out->tpage & ~page_blend_bits) | static_cast<u32>(render_mode) << 5);
    }
    for (u32 i = 0; i < out->count; ++i) {
        const u8 *const uv = primitive + sizeof(u32) * (1 + i);
        out->uv[i][0] = uv[0];
        out->uv[i][1] = uv[1];
    }
    return true;
}
} // namespace effect_faces
} // namespace kf_game

using namespace kf_game;
using namespace kf_game::effect_faces;

extern "C" int kf_game_each_effect_face(KfEffectLooks looks, void (*visit)(const KfEffectFace *face, void *context),
                                        void *context) {
    AssetHeader *const asset = scene_display_sys.asset_registry_entries[first_effect_model + looks.model];
    if (!asset)
        return 0;
    const TmdHeader *const model = ASSET_TMD(asset);
    const u32 index = object_of(looks.clip);
    if (index >= model->object_count)
        return 0;
    const u8 *const sections = reinterpret_cast<const u8 *>(model) + TMD_HEADER_BYTES;
    const TmdObject &object = reinterpret_cast<const TmdObject *>(sections)[index];
    if (object.primitive_count > most_primitives)
        return 0;
    const u8 *primitive = sections + object.primitive_offset;
    for (u32 i = 0; i < object.primitive_count; ++i) {
        KfEffectFace face;
        if (find_face(primitive, looks.render_mode, &face))
            visit(&face, context);
        primitive += sizeof(u32) * (primitive[1] + 1);
    }
    return 1;
}
