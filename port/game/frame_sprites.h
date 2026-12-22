// Flat textured rectangles put into the frame GAME is about to show, for the
// port's own drawing over the picture. Included inside namespace kf_game,
// after <kf/game/graphics.h> and <kf/game/menu.h>. The menu's own routines
// write where the menu's frame left off, so they cannot be used in play.
//
// Everything is drawn at the menu's depth, in front of the scene and the HUD;
// what is added later is behind what was added before.
#ifndef KF_GAME_FRAME_SPRITES_H
#define KF_GAME_FRAME_SPRITES_H

namespace frame_sprites {
struct Texels {
    u16 tpage, clut;
    u8 u, v;
};
struct Colour {
    u8 r, g, b; // 128 leaves the texture as it is
};

// Whether the frame has space for this many more rectangles.
inline bool room_for(s32 count) {
    const PrimitiveBuffer &buffer = *scene_display_sys.display_state.primitive_buffer;
    return (buffer.end - buffer.cursor) / static_cast<s32>(sizeof(POLY_FT4)) > count;
}

// A rectangle of the texture at its own size. Ask room_for first.
inline void add(const Texels &from, s32 x, s32 y, s32 width, s32 height, Colour colour) {
    PrimitiveBuffer &buffer = *scene_display_sys.display_state.primitive_buffer;
    POLY_FT4 *quad = reinterpret_cast<POLY_FT4 *>(buffer.cursor);
    SetPolyFT4(quad);
    setRGB0(quad, colour.r, colour.g, colour.b);
    quad->tpage = from.tpage;
    quad->clut = from.clut;
    setXYWH(quad, x, y, width, height);
    setUVWH(quad, from.u, from.v, width, height);
    AddPrim(&scene_display_sys.display_state.ordering_table[MENU_CONTENT_OT_DEPTH], quad);
    buffer.cursor = reinterpret_cast<u8 *>(quad + 1);
}
} // namespace frame_sprites

#endif // KF_GAME_FRAME_SPRITES_H
