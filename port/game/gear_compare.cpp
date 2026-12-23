// GAME's half of the gear comparison (kf/platform/gear_compare.h). Compiled
// into GAME like an original unit, so it calls the game's own stat arithmetic
// and menu drawing.
#include <kf/psx/libc.h>
#include <kf/platform/game_hooks.h>
#include <kf/platform/gear_compare.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/item.h>
#include <kf/game/menu.h>
#include <kf/game/player.h>

namespace gear_compare {
// menu_equipment_category_controller's categories (menu_root.cpp's
// MENU_CATEGORY_*), as the equipment page passes them; -1 outside it.
enum {
    CATEGORY_NONE = -1,
    CATEGORY_WEAPON = 0,
    CATEGORY_ARM = 2,
    CATEGORY_HEAD = 3,
    CATEGORY_BODY = 4,
    CATEGORY_LEG = 5,
    CATEGORY_SHIELD = 6,
    CATEGORY_ACCESSORY = 7,
    CATEGORY_EXTRA = 8
};
s32 page_category = CATEGORY_NONE;

// main's layouts, in the console's 320x240.
constexpr s32 max_rows = 24;
constexpr s32 margin = 6;
constexpr s32 column_heads_left = 4; // of the numbers under them

// The equipment page's: between the title, which ends at about y 36, and the item list's window at about
// 160. One that would reach the list moves up toward the title.
constexpr s32 panel_x = 99, panel_top = 40, panel_highest = 38, panel_lowest_bottom = 158;
constexpr s32 panel_width = 170, panel_row = 13;
constexpr s32 panel_label = 8, panel_before = 92, panel_after = 128;

// A shop's: only about 80 lines are free under GOLD and NUMBER, so the rows flow into two columns of
// three-letter names.
constexpr s32 shop_x = 92, shop_top = 78, shop_row = 12;
constexpr s32 shop_label = 8, shop_cell = 84, shop_before = 30, shop_after = 56;
constexpr s32 shop_before_head_left = 6; // of its numbers: two Japanese letters are wider than the columns are apart

// The status page's names (menu_draw_combat_attributes), indexed by stat.
const char *const stat_names[KF_GEAR_STAT_COUNT] = {
    "STR POWER", "MAG POWER", " SLASH", " CHOP", " STAB", " HOLY MAGIC", " FIRE MAGIC", " EARTH MAGIC",
    " WIND MAGIC", " WATER MAGIC", " SLASH", " CHOP", " STAB", " POISON", " DARK MAGIC", " FIRE MAGIC",
    " EARTH MAGIC", " WIND MAGIC", " WATER MAGIC"};
const char *const short_names[KF_GEAR_STAT_COUNT] = {"STR", "MAG", "SLA", "CHP", "STB", "HLY", "FIR",
                                                     "ERT", "WND", "WTR", "SLA", "CHP", "STB", "PSN",
                                                     "DRK", "FIR", "ERT", "WND", "WTR"};

// The equipped byte an item goes into, or null for one that is not gear.
EnumStorage<ObjectId, u8> *slot_for(s32 item) {
    switch (page_category) {
    case CATEGORY_WEAPON: return &cur_avatar_status.equipped_weapon_id;
    case CATEGORY_ARM: return &cur_avatar_status.equipped_arm_id;
    case CATEGORY_HEAD: return &cur_avatar_status.equipped_head_id;
    case CATEGORY_BODY: return &cur_avatar_status.equipped_body_id;
    case CATEGORY_LEG: return &cur_avatar_status.equipped_leg_id;
    case CATEGORY_SHIELD: return &cur_avatar_status.equipped_shield_id;
    case CATEGORY_ACCESSORY: return &cur_avatar_status.equipped_accessory_id;
    case CATEGORY_EXTRA: return &cur_avatar_status.equipped_extra_id;
    default: break;
    }
    // A shop: by the item's range; a ring takes an empty ring slot first.
    if (item >= ITEM_WEAPON_FIRST && item <= ITEM_WEAPON_LAST) return &cur_avatar_status.equipped_weapon_id;
    if (item >= ITEM_HEAD_FIRST && item <= ITEM_HEAD_LAST) return &cur_avatar_status.equipped_head_id;
    if (item >= ITEM_BODY_FIRST && item <= ITEM_BODY_LAST) return &cur_avatar_status.equipped_body_id;
    if (item >= ITEM_ARM_FIRST && item <= ITEM_ARM_LAST) return &cur_avatar_status.equipped_arm_id;
    if (item >= ITEM_LEG_FIRST && item <= ITEM_LEG_LAST) return &cur_avatar_status.equipped_leg_id;
    if (item >= ITEM_SHIELD_FIRST && item <= ITEM_SHIELD_LAST) return &cur_avatar_status.equipped_shield_id;
    if (item >= ITEM_ACCESSORY_FIRST && item <= ITEM_ACCESSORY_LAST)
        return cur_avatar_status.equipped_accessory_id != OBJECT_NONE &&
                       cur_avatar_status.equipped_extra_id == OBJECT_NONE
                   ? &cur_avatar_status.equipped_extra_id
                   : &cur_avatar_status.equipped_accessory_id;
    return NULL;
}

KfGearStats read_stats() {
    KfGearStats stats;
    stats.values[KF_GEAR_POWER] = cur_avatar_status.physical_power;
    stats.values[KF_GEAR_MAGIC] = cur_avatar_status.magic;
    for (s32 i = 0; i < 8; i++)
        stats.values[KF_GEAR_ATTACK + i] = cur_avatar_status.attack_components[i];
    for (s32 i = 0; i < 9; i++)
        stats.values[KF_GEAR_DEFENSE + i] = cur_avatar_status.combat_components[i];
    return stats;
}

void write_stats(const KfGearStats &stats) {
    cur_avatar_status.physical_power = static_cast<u16>(stats.values[KF_GEAR_POWER]);
    cur_avatar_status.magic = static_cast<u16>(stats.values[KF_GEAR_MAGIC]);
    for (s32 i = 0; i < 8; i++)
        cur_avatar_status.attack_components[i] = static_cast<u16>(stats.values[KF_GEAR_ATTACK + i]);
    for (s32 i = 0; i < 9; i++)
        cur_avatar_status.combat_components[i] = static_cast<u16>(stats.values[KF_GEAR_DEFENSE + i]);
}

// The stats with item in its slot, by the game's own arithmetic; nothing is
// left changed.
KfGearStats stats_with(EnumStorage<ObjectId, u8> *slot, s32 item) {
    const KfGearStats now = read_stats();
    const EnumStorage<ObjectId, u8> equipped = *slot;
    *slot = enum_decode<ObjectId>(static_cast<u8>(item));
    player_recalculate_combat_stats();
    const KfGearStats after = read_stats();
    *slot = equipped;
    write_stats(now);
    return after;
}

void draw_text(s32 x, s32 y, const char *text) {
    MenuGlyphString string;
    s32 at = 0;
    string.position.x = x;
    string.position.y = y;
    for (; text[at] != '\0' && at < MENU_GLYPHS_PER_ROW - 1; at++)
        string.glyphs.codes[at] = text[at] == ' ' ? MENU_GLYPH_SPACE : static_cast<u8>(MENU_GLYPH_A + (text[at] - 'A'));
    string.glyphs.codes[at] = MENU_TEXT_END;
    menu_draw_string(&menu_sprite_defs[MENU_SPRITE_GLYPH_ATLAS], &string);
}

void draw_heading(s32 x, s32 y, s32 label) {
    MenuGlyphString string;
    string.position.x = x;
    string.position.y = y;
    for (s32 at = 0; at < MENU_GLYPHS_PER_ROW; at++)
        string.glyphs.codes[at] = menu_header_labels[label].codes[at];
    string.glyphs.codes[MENU_GLYPHS_PER_ROW - 1] = MENU_TEXT_END;
    menu_draw_string(&menu_sprite_defs[MENU_SPRITE_GLYPH_ATLAS], &string);
}

// Three digits; a fourth goes to the left.
void draw_number(s32 x, s32 y, int value) {
    const s32 digits = value > 999 ? 4 : 3;
    MenuGlyphString string;
    string.position.x = x - (digits - 3) * MENU_DIGIT_ADVANCE;
    string.position.y = y;
    menu_format_number(static_cast<s32>(value), digits, FORMAT_PAD_SPACES, MENU_FORMAT_STYLE_PLAIN,
                       string.glyphs.codes);
    menu_draw_number(&menu_sprite_defs[MENU_SPRITE_NUMBER_ATLAS], &string);
}

void draw_group_heading(s32 x, s32 y, const KfGearRow &row) {
    draw_heading(x, y, row.kind == KF_GEAR_ROW_OFFENSE ? 2 : 3);
}

bool is_heading(const KfGearRow &row) {
    return row.kind == KF_GEAR_ROW_OFFENSE || row.kind == KF_GEAR_ROW_DEFENSE;
}

// Some lines of one piece of the window's picture.
struct Band {
    s32 y, height;
    s32 skipped; // lines of the picture above them
};
void draw_window_piece(s32 x, const Band &band, const MenuSpriteDef &whole, s32 width) {
    MenuSpriteDef piece = whole;
    piece.v = static_cast<u16>(piece.v + band.skipped);
    piece.width = static_cast<s16>(width);
    piece.height = static_cast<s16>(band.height);
    MenuPoint at;
    at.x = static_cast<s16>(x + MENU_TRANSLUCENT_SPRITE_OFFSET);
    at.y = static_cast<s16>(band.y + MENU_TRANSLUCENT_SPRITE_OFFSET);
    menu_blit_sprite_translucent(&piece, &at);
}

// The left, middle and right pieces across a window, the middle one repeated.
void draw_window_band(s32 x, s32 width, const Band &band, const MenuSpriteDef *pieces) {
    const s32 right = x + width - pieces[2].width;
    draw_window_piece(x, band, pieces[0], pieces[0].width);
    for (s32 at = x + pieces[0].width; at < right; at += pieces[1].width)
        draw_window_piece(at, band, pieces[1], right - at < pieces[1].width ? right - at : pieces[1].width);
    draw_window_piece(right, band, pieces[2], pieces[2].width);
}

// The game's window. Its own routine stretches the middle by (height - 94), so a lower one would fold its
// edges over each other: that is made of the top's upper lines and the bottom's lower ones.
void draw_window(s32 x, s32 y, s32 width, s32 height) {
    constexpr s32 least_height = 94; // MENU_PANEL_BASE_SPAN
    if (height >= least_height) {
        menu_draw_nine_slice_panel(x, y, width, height, 1, 2);
        return;
    }
    const MenuSpriteDef *top = &menu_sprite_defs[MENU_SPRITE_PANEL_TOP_LEFT];
    const MenuSpriteDef *middle = top + 3, *bottom = top + 6;
    const s32 edge = height / 2 < top->height ? height / 2 : top->height;
    draw_window_band(x, width, {y, edge, 0}, top);
    for (s32 at = edge; at < height - edge;) {
        const s32 left_over = height - edge - at;
        const s32 lines = left_over < middle->height ? left_over : middle->height;
        draw_window_band(x, width, {y + at, lines, 0}, middle);
        at += lines;
    }
    draw_window_band(x, width, {y + height - edge, edge, bottom->height - edge}, bottom);
}

void draw_column_heads(s32 before_x, s32 after_x, s32 y) {
    draw_text(before_x, y, "NOW");
    // The space keeps it apart from the save list's NEW, which Japanese has as "start".
    draw_text(after_x - MENU_DIGIT_ADVANCE, y, " NEW");
}

void draw_panel(const KfGearRow *rows, s32 count) {
    // NOW and NEW share the first line with a group's heading when that comes first.
    const s32 shared = count > 0 && is_heading(rows[0]) ? 1 : 0;
    const s32 lines = 1 + (count == 0 ? 1 : count - shared);
    const s32 height = lines * panel_row + 2 * margin;
    s32 top = panel_top;
    if (top + height > panel_lowest_bottom)
        top = panel_lowest_bottom - height < panel_highest ? panel_highest : panel_lowest_bottom - height;
    s32 y = top + margin;
    if (shared != 0)
        draw_group_heading(panel_x + panel_label, y, rows[0]);
    draw_column_heads(panel_x + panel_before - column_heads_left, panel_x + panel_after - column_heads_left, y);
    y += panel_row;
    if (count == 0)
        draw_text(panel_x + panel_label, y, "NO CHANGE");
    for (s32 i = shared; i < count; i++, y += panel_row) {
        const KfGearRow &row = rows[i];
        if (is_heading(row)) {
            draw_group_heading(panel_x + panel_label, y, row);
            continue;
        }
        draw_text(panel_x + panel_label, y, row.kind == KF_GEAR_ROW_TOTAL ? " TOTAL" : stat_names[row.stat]);
        draw_number(panel_x + panel_before, y, row.before);
        draw_number(panel_x + panel_after, y, row.after);
    }
    draw_window(panel_x, top, panel_width, height); // last, so it lands under the text
}

void draw_shop_panel(const KfGearRow *rows, s32 count) {
    KfGearRow cells[max_rows];
    s32 headings = 0, used = 0;
    for (s32 i = 0; i < count; i++)
        headings += is_heading(rows[i]) ? 1 : 0;
    for (s32 i = 0; i < count; i++)
        if (headings > 1 || !is_heading(rows[i])) // one group needs no heading
            cells[used++] = rows[i];
    const s32 column_cells = used > 1 ? (used + 1) / 2 : 1;
    const s32 columns = used > column_cells ? 2 : 1;
    const s32 first_y = shop_top + margin;
    for (s32 column = 0; column < columns; column++) {
        const s32 x = shop_x + shop_label + column * shop_cell;
        draw_column_heads(x + shop_before - shop_before_head_left, x + shop_after - column_heads_left, first_y);
    }
    if (used == 0)
        draw_text(shop_x + shop_label, first_y + shop_row, "NO CHANGE");
    for (s32 i = 0; i < used; i++) {
        const KfGearRow &cell = cells[i];
        const s32 x = shop_x + shop_label + i / column_cells * shop_cell;
        const s32 y = first_y + shop_row * (1 + i % column_cells);
        if (is_heading(cell)) {
            draw_group_heading(x, y, cell);
            continue;
        }
        draw_text(x, y, cell.kind == KF_GEAR_ROW_TOTAL ? "TOT" : short_names[cell.stat]);
        draw_number(x + shop_before, y, cell.before);
        draw_number(x + shop_after, y, cell.after);
    }
    draw_window(shop_x, shop_top, 2 * shop_label + columns * shop_cell - 6, 2 * margin + (1 + column_cells) * shop_row);
}

bool in_shop(s32 render_mode) {
    return render_mode == enum_value(MENU_LIST_SHOP_BUY) || render_mode == enum_value(MENU_LIST_TRADE) ||
           render_mode == enum_value(MENU_LIST_STOCK_BUY);
}
} // namespace gear_compare
} // namespace kf_game

using namespace kf_game;

extern "C" void kf_game_gear_compare_category(int category) {
    gear_compare::page_category = static_cast<s32>(category);
}

extern "C" void kf_game_gear_compare_draw(int render_mode, int item) {
    using namespace gear_compare;
    const bool shop = in_shop(static_cast<s32>(render_mode));
    if (!shop && render_mode != enum_value(MENU_LIST_EQUIPMENT_CATEGORY))
        return;
    EnumStorage<ObjectId, u8> *slot = slot_for(static_cast<s32>(item));
    if (slot == NULL)
        return;
    constexpr s32 weapon_records = sizeof g_weapon_table / sizeof g_weapon_table[0];
    if (slot == &cur_avatar_status.equipped_weapon_id && item != enum_encode<u8>(OBJECT_NONE) && item >= weapon_records)
        return; // an unused id: it has no stats to compare
    const KfGearStats before = read_stats();
    const KfGearStats after = stats_with(slot, static_cast<s32>(item));
    KfGearRow rows[max_rows];
    const s32 count = kf_gear_compare_rows(&before, &after, rows, max_rows);
    if (count < 0)
        return;
    if (shop)
        draw_shop_panel(rows, count);
    else
        draw_panel(rows, count);
}
