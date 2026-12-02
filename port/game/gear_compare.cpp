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

// The panel, in the console's 320x240: rows 13 px apart from (99, 40), slid up
// toward the title when it would reach the item list.
constexpr s32 panel_x = 99;
constexpr s32 panel_top = 40;
constexpr s32 panel_highest = 36;
constexpr s32 panel_lowest_bottom = 160;
constexpr s32 row_step = 13;
constexpr s32 before_column = 92;
constexpr s32 after_column = 136;
constexpr s32 panel_width = 184;
constexpr s32 panel_margin = 6;
constexpr s32 max_rows = 24;
constexpr s32 panel_min_window_height = 94; // menu_draw_nine_slice_panel's MENU_PANEL_BASE_SPAN

// The status page's names (menu_draw_combat_attributes), indexed by stat.
const char *const stat_names[KF_GEAR_STAT_COUNT] = {
    "STR POWER", "MAG POWER", " SLASH", " CHOP", " STAB", " HOLY MAGIC", " FIRE MAGIC", " EARTH MAGIC",
    " WIND MAGIC", " WATER MAGIC", " SLASH", " CHOP", " STAB", " POISON", " DARK MAGIC", " FIRE MAGIC",
    " EARTH MAGIC", " WIND MAGIC", " WATER MAGIC"};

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

void draw_number(s32 x, s32 y, long value) {
    MenuGlyphString string;
    string.position.x = x;
    string.position.y = y;
    menu_format_number(static_cast<s32>(value), 5, FORMAT_PAD_SPACES, MENU_FORMAT_STYLE_PLAIN, string.glyphs.codes);
    menu_draw_number(&menu_sprite_defs[MENU_SPRITE_NUMBER_ATLAS], &string);
}
} // namespace gear_compare
} // namespace kf_game

using namespace kf_game;

extern "C" void kf_game_gear_compare_category(long category) {
    gear_compare::page_category = static_cast<s32>(category);
}

extern "C" void kf_game_gear_compare_draw(long render_mode, long item) {
    using namespace gear_compare;
    if (render_mode != enum_value(MENU_LIST_EQUIPMENT_CATEGORY) && render_mode != enum_value(MENU_LIST_SHOP_BUY))
        return;
    EnumStorage<ObjectId, u8> *slot = slot_for(static_cast<s32>(item));
    if (slot == NULL)
        return;
    const KfGearStats before = read_stats();
    const KfGearStats after = stats_with(slot, static_cast<s32>(item));
    KfGearRow rows[max_rows];
    const s32 count = kf_gear_compare_rows(&before, &after, rows, max_rows);
    if (count == 0)
        return;
    const s32 height = count * row_step;
    s32 y = panel_top;
    if (y + height + 2 * panel_margin > panel_lowest_bottom + panel_margin)
        y = panel_lowest_bottom - height < panel_highest ? panel_highest : panel_lowest_bottom - height;
    const s32 top = y;
    for (s32 i = 0; i < count; i++, y += row_step) {
        const KfGearRow &row = rows[i];
        switch (row.kind) {
        case KF_GEAR_ROW_OFFENSE: draw_heading(panel_x, y, 2); continue;
        case KF_GEAR_ROW_DEFENSE: draw_heading(panel_x, y, 3); continue;
        case KF_GEAR_ROW_TOTAL: draw_text(panel_x, y, " TOTAL"); break;
        default: draw_text(panel_x, y, stat_names[row.stat]); break;
        }
        draw_number(panel_x + before_column, y, row.before);
        draw_number(panel_x + after_column, y, row.after);
    }
    // Drawn last, so it lands under the text. The window stretches its middle
    // row by (height - 94), so a shorter one would fold its edges over each other.
    s32 window_height = height + 2 * panel_margin;
    if (window_height < panel_min_window_height)
        window_height = panel_min_window_height;
    menu_draw_nine_slice_panel(panel_x - panel_margin, top - panel_margin, panel_width, window_height, 1, 2);
}
