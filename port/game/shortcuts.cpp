// GAME's half of Shortcuts (kf/platform/shortcuts.h): the player's presses, and the
// page that asks which place a pick goes in. Compiled into GAME like an original unit.
#include <kf/psx/libc.h>
#include <kf/platform/menu_font.h>
#include <kf/platform/shortcut_hooks.h>
#include "shortcut_equipment.h"

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/audio.h>
#include <kf/game/card.h>
#include <kf/game/effect.h>
#include <kf/game/event_counter.h>
#include <kf/game/game.h>
#include <kf/game/menu.h>

namespace shortcuts {
constexpr s32 menu_volume = 48;
constexpr s32 frames_per_read = 2; // the menu's loops draw both display buffers for each read
// The box that says what is being placed, right of the page's title.
constexpr s32 pick_x = 153, pick_y = 19, pick_width = 112;

// The Select shortcut, and Select itself, as the player has them while a hotkey is lent to them.
struct Lent {
    b32 active;
    EffectKind magic;
    EnumStorage<ObjectId, u8> item;
    u16 current, previous;
};
Lent lent;

void lend(KfHeld held) {
    lent.active = TRUE;
    lent.magic = cur_avatar_status.secondary_magic_shortcut_id;
    lent.item = cur_avatar_status.secondary_item_shortcut_id;
    lent.current = cur_avatar_status.pad_buttons.current;
    lent.previous = cur_avatar_status.pad_buttons.previous;
    cur_avatar_status.secondary_magic_shortcut_id = enum_decode<EffectKind>(held.spell);
    cur_avatar_status.secondary_item_shortcut_id = enum_decode<ObjectId>(held.item);
    cur_avatar_status.pad_buttons.current |= pad_secondary_shortcut_mask;
    cur_avatar_status.pad_buttons.previous &= ~pad_secondary_shortcut_mask;
}

void put_glyphs(u8 *glyphs, const char *text) {
    s32 at = 0;
    for (; text[at] != '\0' && at < MENU_GLYPHS_PER_ROW - 1; at++) {
        const int glyph = kf_menu_glyph(text[at]);
        glyphs[at] = static_cast<u8>(glyph == KF_MENU_GLYPH_NONE ? KF_MENU_GLYPH_SPACE : glyph);
    }
    glyphs[at] = MENU_TEXT_END;
}

void copy_glyphs(u8 *to, const u8 *from) {
    for (s32 i = 0; i < MENU_GLYPHS_PER_ROW; i++)
        to[i] = from[i];
}

void put_name(u8 *glyphs, KfHeld held, const char *none) {
    if (held.spell < KF_SPELLS)
        copy_glyphs(glyphs, menu_glyph_rows_extra[held.spell].codes);
    else if (held.item < ITEM_ID_COUNT)
        copy_glyphs(glyphs, menu_glyph_rows[held.item].codes);
    else
        put_glyphs(glyphs, none);
}

struct PlacePage {
    MenuRenderList menu;
    MenuGlyphRow names[KF_HOTKEYS];
    MenuLabelSuffix holds[KF_HOTKEYS];
    MenuGlyphString pick;
};

void fill_page(PlacePage &shown, KfShortcutPage page, KfHeld picked, const KfEquipped &equipped) {
    char text[KF_SHORTCUT_TEXT];
    const s32 places = page == KF_PAGE_HOTKEY ? KF_HOTKEYS : KF_HAND_SLOTS;
    menu_list_init(&shown.menu.list, MENU_WINDOW_ROOT, 0);
    kf_hook_shortcut_title(page, text);
    put_glyphs(shown.menu.list.title.glyphs.codes, text);
    for (s32 place = 0; place < places; place++) {
        kf_hook_shortcut_place_name(page, place, text);
        put_glyphs(shown.names[place].codes, text);
        put_name(shown.holds[place].codes, kf_hook_shortcut_place_holds(page, place, &equipped), "EMPTY");
    }
    shown.menu.list.entry_count = static_cast<u8>(places);
    shown.menu.list.visible_rows = static_cast<u8>(places);
    shown.menu.list.glyphs_per_entry = MENU_GLYPHS_PER_ROW;
    shown.menu.row_glyphs = shown.names[0].codes;
    shown.menu.detail_rows = shown.holds;

    put_name(shown.pick.glyphs.codes, picked, "REMOVE");
    s32 length = 0;
    while (length < MENU_GLYPHS_PER_ROW && shown.pick.glyphs.codes[length] != MENU_TEXT_END)
        length++;
    const s32 spare = pick_width - length * MENU_GLYPH_ADVANCE;
    shown.pick.position.x = static_cast<s16>(pick_x + (spare > 0 ? spare / 2 : 0));
    shown.pick.position.y = pick_y;
}

void show_page(const PlacePage &shown) {
    const MenuPoint box = {pick_x, pick_y};
    for (s32 frame = 0; frame < frames_per_read; frame++) {
        menu_frame_begin();
        menu_render_list(&shown.menu.list, MENU_LIST_EQUIPMENT);
        menu_blit_sprite_translucent(&menu_sprite_defs[MENU_SPRITE_PANEL_BACKGROUND], &box);
        menu_draw_string(&menu_sprite_defs[MENU_SPRITE_GLYPH_ATLAS], &shown.pick);
        menu_present_frame();
    }
}

// The place chosen, or -1 when the player backed out.
s32 ask_place(PlacePage &shown) {
    b32 confirmed = FALSE;
    s32 outcome = MENU_RESULT_PENDING;
    show_page(shown);
    input_wait_release(); // the press that chose the item
    for (;;) {
        menu_update_list_input(&shown.menu.list, NULL, &confirmed, &outcome);
        if (confirmed == TRUE)
            menu_play_sound_cue(MENU_SOUND_CONFIRM);
        show_page(shown);
        if (confirmed == TRUE || outcome != MENU_RESULT_PENDING) {
            input_wait_release();
            return confirmed == TRUE ? shown.menu.list.selected_index : -1;
        }
    }
}
} // namespace shortcuts
} // namespace kf_game

using namespace kf_game;

extern "C" KfEquipped kf_game_equipped(void) {
    KfEquipped equipped;
    equipped.weapon = enum_encode<u8>(cur_avatar_status.equipped_weapon_id);
    equipped.spell = enum_encode<u8>(cur_avatar_status.primary_magic_shortcut_id);
    equipped.select.spell = enum_encode<u8>(cur_avatar_status.secondary_magic_shortcut_id);
    equipped.select.item = enum_encode<u8>(cur_avatar_status.secondary_item_shortcut_id);
    equipped.swinging = cur_avatar_status.weapon_attack_phase != WEAPON_ATTACK_INACTIVE;
    equipped.item_counts = event_item_counters_table;
    for (s32 i = 0; i < KF_SPELLS; i++)
        equipped.spell_costs[i] = effect_status.magic_records[i].mp_cost;
    return equipped;
}

extern "C" void kf_game_shortcuts_update(void) {
    using namespace shortcuts;
    if (!kf_hook_shortcuts_on())
        return;
    auto &pad = cur_avatar_status.pad_buttons;
    pad.current = static_cast<u16>(kf_hook_shortcut_pad(pad.current));
    KfEquipped equipped = kf_game_equipped();
    const u32 select = pad_secondary_shortcut_mask;
    const KfShortcutTurn turn =
        kf_hook_shortcut_turn(&equipped, (pad.current & select) != 0 && (pad.previous & select) == 0);
    if (turn.swaps_weapon)
        player_equip_weapon(enum_decode<ObjectId>(turn.weapon));
    if (turn.swaps_spell)
        player_set_primary_magic_shortcut_id(enum_decode<EffectKind>(turn.spell));
    for (int i = 0; i < turn.sound_count; i++)
        audio_key_on(turn.sounds[i], menu_volume, menu_volume, 0);
    equipped = kf_game_equipped();
    kf_game_prepare_shortcut_cards(&equipped);
    if (turn.uses)
        lend(turn.held);
}

extern "C" void kf_game_shortcuts_done(void) {
    using namespace shortcuts;
    if (!lent.active)
        return;
    const u32 select = pad_secondary_shortcut_mask;
    auto &pad = cur_avatar_status.pad_buttons;
    lent.active = FALSE;
    cur_avatar_status.secondary_magic_shortcut_id = lent.magic;
    cur_avatar_status.secondary_item_shortcut_id = lent.item;
    pad.current = static_cast<u16>((pad.current & ~select) | (lent.current & select));
    pad.previous = static_cast<u16>((pad.previous & ~select) | (lent.previous & select));
}

extern "C" int kf_game_shortcut_assign(enum KfShortcutPage page, int spell, int item) {
    using namespace shortcuts;
    if (!kf_hook_shortcuts_on())
        return TRUE;
    const KfHeld picked = {static_cast<u8>(spell), static_cast<u8>(item)};
    const KfEquipped equipped = kf_game_equipped();
    PlacePage shown;
    fill_page(shown, page, picked, equipped);
    const s32 place = ask_place(shown);
    return place >= 0 && kf_hook_shortcut_assign(page, place, picked, &equipped);
}

extern "C" void kf_game_shortcut_row_label(unsigned char *glyphs) {
    char text[KF_SHORTCUT_TEXT];
    if (kf_hook_shortcut_row_label(text))
        shortcuts::put_glyphs(glyphs, text);
}
