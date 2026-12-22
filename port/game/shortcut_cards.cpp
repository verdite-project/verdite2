// Shortcuts' three cards, bottom left on the HUD: the spell, the current hotkey and
// the weapon, each its item's own model in the HP panel's own frame. Laid out in the
// console's pixels, as main's HandsHud. Compiled into GAME like an original unit.
#include <kf/psx/libc.h>
#include <kf/platform/game_hooks.h>
#include "shortcut_equipment.h"

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/cd.h>
#include <kf/game/graphics.h>
#include <kf/game/menu.h>
#include <kf/game/player.h>
#include <kf/game/render_mask.h>
#include <kf/game/render_model.h>
#include <kf/game/tmd.h>
#include <kf/game/tmd_packets.h>
#include <kf/lib/display_mode.h>
#include <kf/lib/math.h>
#include <kf/game/resources.h>
#include <psyq/sdk.h>

namespace shortcut_cards {
constexpr s32 panel_row = 13;   // render_model_rows: the HP panel's frame,
constexpr s32 contents_row = 1; // and the first thing in it
constexpr s32 card_width = 28, card_height = 42, card_gap = 1;
constexpr s32 hotkey_drop = 14; // the hotkey's card, below the hands'
constexpr s32 bevel_less = 3;   // the panel's bevel, this many pixels a side narrower
constexpr s32 most_frame_vertices = 24;
constexpr s32 model_bytes = 0x10000;
constexpr s32 packet_room = 12000; // more than the cards ever take of the picture's packets
constexpr s32 number_depth = 1;
constexpr s32 number_brightness = 104; // as the menu draws them
constexpr s32 preview_back_color = 60, preview_fog = 0x59d8; // as the menu's preview lights an item

// The models read, one a card.
u_long model_memory[KF_CARD_COUNT][model_bytes / sizeof(u_long)];
u8 model_items[KF_CARD_COUNT] = {KF_NOTHING, KF_NOTHING, KF_NOTHING};
KfCardContents cards[KF_CARD_COUNT] = {{KF_NOTHING, 0, -1}, {KF_NOTHING, 0, -1}, {KF_NOTHING, 0, -1}};

struct Bevel {
    s32 x, y;
};

TmdHeader *model_of(s32 card) { return reinterpret_cast<TmdHeader *>(model_memory[card]); }

void read_model(s32 card, u8 item) {
    model_items[card] = KF_NOTHING;
    if (item >= ITEM_ID_COUNT)
        return;
    const u32 bytes = cd_archive_entry_extent(RESOURCE_ARCHIVE_ITEM, item, NULL);
    if (bytes == 0 || bytes > model_bytes)
        return;
    cd_archive_read(RESOURCE_ARCHIVE_ITEM, item, model_memory[card]);
    TmdHeader *selected = scene_display_sys.tmd_state.current_asset;
    scene_display_sys.tmd_state.current_asset = model_of(card);
    tmd_prepare_primitive_indices(model_of(card));
    scene_display_sys.tmd_state.current_asset = selected;
    model_items[card] = item;
}

u8 *packets() { return scene_display_sys.display_state.primitive_buffer->cursor; }

b32 has_room() {
    const PrimitiveBuffer *buffer = scene_display_sys.display_state.primitive_buffer;
    return buffer->end - buffer->cursor > packet_room;
}

s32 whole_units(s32 pixels, s32 scale) { return (pixels * FIXED12_ONE + scale - 1) / scale; }

s32 rounded(s32 value, s32 by, s32 over) { return (2 * value * by + over) / (2 * over); }

// A coordinate of a frame full units long with a bevel units deep, as a pixel of one
// pixels long with a bevel to deep.
s32 moved(s32 value, s32 full, s32 bevel, s32 to, s32 pixels) {
    if (value <= bevel)
        return rounded(value, to, bevel);
    if (value >= full - bevel)
        return pixels - rounded(full - value, to, bevel);
    return rounded(value, pixels, full);
}

struct FrameShape {
    s32 full_x, full_y, bevel_x, bevel_y;
};
FrameShape shape_of(const SVECTOR *vertices, s32 count) {
    FrameShape shape = {0, 0, 0x7fff, 0x7fff};
    for (s32 i = 0; i < count; i++) {
        const SVECTOR &vertex = vertices[i];
        if (vertex.vx > shape.full_x) shape.full_x = vertex.vx;
        if (vertex.vy > shape.full_y) shape.full_y = vertex.vy;
        if (vertex.vx > 0 && vertex.vx < shape.bevel_x) shape.bevel_x = vertex.vx;
        if (vertex.vy > 0 && vertex.vy < shape.bevel_y) shape.bevel_y = vertex.vy;
    }
    return shape;
}

s32 card_bevel(s32 units, s32 scale) {
    const s32 pixels = units * scale / FIXED12_ONE - bevel_less;
    return pixels > 1 ? pixels : 1;
}

void light_as_panel(const RenderModelRow &panel) {
    CollisionRow *lighting = &scene_display_sys.collision_rows[enum_encode<u8>(panel.lighting_index)];
    fog_set_near(lighting->filter.angle);
    SetBackColor(lighting->filter.kinds.types[0], lighting->filter.kinds.types[1], lighting->filter.kinds.types[2]);
    SetColorMatrix((MATRIX *)&lighting->motion);
    SetLightMatrix((MATRIX *)&lighting->rotations[0]);
}

// The HP panel's frame round box: its vertices moved, not scaled, and each to a whole
// pixel, so its bevel is as wide on both sides at any size.
Bevel draw_frame(s32 card, const KfCardBox &box) {
    const RenderModelRow &panel = render_model_rows[panel_row];
    SVECTOR vertices[most_frame_vertices];
    MATRIX place = {};
    asset_registry_select(panel.asset_id);
    TmdObject *object = tmd_get_object(0);
    const s32 count = object->vertex_count;
    if (count == 0 || count > most_frame_vertices)
        return {0, 0};
    const SVECTOR *own = TMD_OBJECT_VERTICES(scene_display_sys.tmd_state.current_asset, object);
    const FrameShape shape = shape_of(own, count);
    const Bevel bevel = {card_bevel(shape.bevel_x, panel.scale.vx), card_bevel(shape.bevel_y, panel.scale.vy)};
    for (s32 i = 0; i < count; i++) {
        vertices[i] = own[i];
        vertices[i].vx = whole_units(moved(own[i].vx, shape.full_x, shape.bevel_x, bevel.x, box.width), panel.scale.vx);
        vertices[i].vy = whole_units(moved(own[i].vy, shape.full_y, shape.bevel_y, bevel.y, box.height), panel.scale.vy);
    }
    place.m[0][0] = panel.scale.vx;
    place.m[1][1] = panel.scale.vy;
    place.m[2][2] = panel.scale.vz;
    place.t[0] = box.x;
    place.t[1] = box.y;
    place.t[2] = panel.translation.vz;
    light_as_panel(panel);
    SetRotMatrix(&place);
    SetTransMatrix(&place);
    kf_hook_drawing(KF_DRAWN_HUD, RENDER_MODEL_ROW_COUNT + card, panel.asset_id);
    const u8 *first = packets();
    tmd_set_current_vertices(vertices);
    tmd_transform_vertices(count);
    render_enqueue_textured_tmd(0, 0);
    kf_hook_card_packets(first, packets(), static_cast<KfCard>(card), KF_CARD_FRAME, NULL);
    return bevel;
}

void draw_model(s32 card, const KfCardBox &inside) {
    KfIconPose pose;
    MATRIX place, light, white;
    if (model_items[card] == KF_NOTHING || model_items[card] != cards[card].model)
        return;
    scene_display_sys.tmd_state.current_asset = model_of(card);
    TmdObject *object = tmd_get_object(0);
    kf_hook_card_pose(model_items[card], TMD_OBJECT_VERTICES(model_of(card), object), object->vertex_count, &inside, &pose);
    for (s32 row = 0; row < 3; row++)
        for (s32 column = 0; column < 3; column++) {
            place.m[row][column] = pose.draw[row][column];
            light.m[row][column] = pose.light[row][column];
            white.m[row][column] = FIXED12_ONE;
        }
    place.t[0] = pose.x;
    place.t[1] = pose.y;
    place.t[2] = render_model_rows[contents_row].translation.vz;
    fog_set_near(preview_fog);
    SetBackColor(preview_back_color, preview_back_color, preview_back_color);
    SetColorMatrix(&white);
    SetLightMatrix(&light);
    SetRotMatrix(&place);
    SetTransMatrix(&place);
    kf_hook_drawing(KF_DRAWN_HUD, RENDER_MODEL_ROW_COUNT + KF_CARD_COUNT + card, model_items[card]);
    const u8 *first = packets();
    tmd_select_object_vertices(0);
    tmd_transform_vertices(object->vertex_count);
    render_enqueue_textured_tmd(0, 0);
    kf_hook_card_packets(first, packets(), static_cast<KfCard>(card), KF_CARD_CONTENTS, &inside);
}

// A cell of the number font, which has the HP panel's digits and some letters.
void draw_cell(s32 x, s32 y, s32 cell) {
    const MenuSpriteDef &font = menu_sprite_defs[MENU_SPRITE_NUMBER_ATLAS];
    const b32 second = cell >= MENU_NUMBER_COLUMN_ROWS;
    auto *cell_face = reinterpret_cast<POLY_FT4 *>(packets());
    SetPolyFT4(cell_face);
    setRGB0(cell_face, number_brightness, number_brightness, number_brightness);
    cell_face->tpage = font.tpage;
    cell_face->clut = font.clut;
    setXYWH(cell_face, x, y, font.width, font.height);
    setUVWH(cell_face, (u8)(font.u + (second ? MENU_NUMBER_COLUMN_WIDTH : 0)),
            (cell - (second ? MENU_NUMBER_COLUMN_ROWS : 0)) * MENU_FONT_CELL_HEIGHT, font.width, font.height);
    AddPrim(&scene_display_sys.display_state.ordering_table[number_depth], cell_face);
    scene_display_sys.display_state.primitive_buffer->cursor = reinterpret_cast<u8 *>(cell_face + 1);
}

// A spell's level as the game's own numerals would be: its 1 is a serifed I, its V and
// X are the ones it spells LV and EXP with. Bottom left.
void draw_level(const KfCardBox &inside, s32 level) {
    static const char *const numerals[] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    enum { CELL_I = 1, CELL_V = 17, CELL_X = 18, NARROW_ADVANCE = 5 };
    const s32 last = COUNTOF(numerals) - 1;
    const MenuSpriteDef &font = menu_sprite_defs[MENU_SPRITE_NUMBER_ATLAS];
    s32 x = inside.x;
    for (const char *letter = numerals[level - 1 < last ? level - 1 : last]; *letter != '\0'; letter++) {
        draw_cell(x, inside.y + inside.height - font.height, *letter == 'I' ? CELL_I : CELL_V);
        x += *letter == 'I' ? NARROW_ADVANCE : font.width;
    }
}

// How many are held, bottom right.
void draw_count(const KfCardBox &inside, s32 count) {
    const MenuSpriteDef &font = menu_sprite_defs[MENU_SPRITE_NUMBER_ATLAS];
    const s32 y = inside.y + inside.height - font.height;
    const s32 shown = count < 99 ? count : 99;
    s32 x = inside.x + inside.width - font.width;
    draw_cell(x, y, shown % 10);
    if (shown > 9)
        draw_cell(x - font.width, y, shown / 10);
}

void draw_card(s32 card, s32 x, s32 y) {
    const s32 grows = kf_hook_card_grows(static_cast<KfCard>(card));
    const KfCardBox box = {x - grows, y - grows, card_width + 2 * grows, card_height + 2 * grows};
    const Bevel bevel = draw_frame(card, box);
    const KfCardBox inside = {x + bevel.x, y + bevel.y, card_width - 2 * bevel.x, card_height - 2 * bevel.y};
    draw_model(card, inside);
    const u8 *first = packets();
    if (cards[card].level > 0)
        draw_level(inside, cards[card].level);
    else if (cards[card].count >= 0)
        draw_count(inside, cards[card].count);
    kf_hook_card_packets(first, packets(), static_cast<KfCard>(card), KF_CARD_CONTENTS, NULL);
}
} // namespace shortcut_cards
} // namespace kf_game

using namespace kf_game;

extern "C" void kf_game_prepare_shortcut_cards(const KfEquipped *equipped) {
    using namespace shortcut_cards;
    kf_hook_cards(equipped, cards);
    for (s32 card = 0; card < KF_CARD_COUNT; card++)
        if (model_items[card] != cards[card].model)
            read_model(card, cards[card].model);
}

extern "C" void kf_game_draw_shortcut_cards(void) {
    using namespace shortcut_cards;
    const RenderModelRow &panel = render_model_rows[panel_row];
    if (!kf_hook_shortcuts_on() || panel.state != SPRITE_VISIBLE || !has_room())
        return;
    // The panel's own margins, from the left and, for its top, from the bottom.
    TmdHeader *selected = scene_display_sys.tmd_state.current_asset;
    const s32 left = panel.translation.vx + kf_hook_hud_shift(panel.translation.vx);
    const s32 low = DISPLAY_HEIGHT - panel.translation.vy - card_height, high = low - hotkey_drop;
    kf_hook_cards_drawn();
    draw_card(KF_CARD_MAGIC, left, high);
    draw_card(KF_CARD_HOTKEY, left + card_width + card_gap, low);
    draw_card(KF_CARD_WEAPON, left + 2 * (card_width + card_gap), high);
    scene_display_sys.tmd_state.current_asset = selected;
}
