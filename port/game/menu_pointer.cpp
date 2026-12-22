// GAME's half of the menu pointer (kf/platform/menu_pointer_hooks.h). Compiled
// into GAME like an original unit: the mouse answers through the game's own
// button masks, sounds and cursor.
#include <kf/psx/libc.h>
#include <kf/platform/menu_pointer_hooks.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/audio.h>
#include <kf/game/card.h>
#include <kf/game/game.h>
#include <kf/game/graphics.h>
#include <kf/game/menu.h>

namespace menu_pointer {
// What the last read of the pad found the mouse asking for: the cursor's part
// of it is asked for after the buttons'.
KfMenuPointerRead asked;

s32 pad_did(u32 held) {
    if (held & (pad_action_mask | pad_menu_mask | pad_start_mask))
        return KF_MENU_PAD_ANSWERED;
    return held != 0 ? KF_MENU_PAD_MOVED : KF_MENU_PAD_IDLE;
}

s32 clamped(s32 value, s32 least, s32 most) {
    if (value < least)
        return least;
    return value > most ? most : value;
}
} // namespace menu_pointer
} // namespace kf_game

using namespace kf_game;

extern "C" unsigned kf_game_menu_pointer_buttons(unsigned held) {
    menu_pointer::asked = kf_hook_menu_pointer_read(menu_pointer::pad_did(held));
    switch (menu_pointer::asked.press) {
    case KF_MENU_POINTER_CONFIRM: return pad_action_mask;
    case KF_MENU_POINTER_BACK: return pad_menu_mask;
    default: return 0;
    }
}

extern "C" int kf_game_menu_pointer_row(int cursor, int count) {
    const s32 row = menu_pointer::asked.row;
    if (row < 0 || row >= count || row == cursor)
        return cursor;
    menu_cursor_animation_direction = MENU_CURSOR_ANIMATION_FORWARD;
    menu_play_sound_cue(MENU_SOUND_CURSOR);
    return row;
}

extern "C" int kf_game_menu_pointer_list(KfMenuListCursor cursor, int count, int visible_rows) {
    const s32 most = count > visible_rows ? count - visible_rows : 0;
    const s32 from = *cursor.scroll_offset;
    const s32 scroll = menu_pointer::asked.scroll == 0 ? from
                                                       : menu_pointer::clamped(from - menu_pointer::asked.scroll, 0, most);
    // The rows pointed at were drawn before the page turned; the selection
    // keeps its place in the window, so it stays under a still pointer.
    const s32 row = menu_pointer::asked.row >= 0 ? menu_pointer::asked.row : *cursor.selected_index;
    const s32 selected = row + scroll - from;
    if (selected < scroll || selected >= count || selected >= scroll + visible_rows)
        return 0;
    const b32 moved = selected != *cursor.selected_index;
    *cursor.scroll_offset = static_cast<u8>(scroll);
    *cursor.selected_index = static_cast<u8>(selected);
    *cursor.cursor_row = static_cast<u8>(selected - scroll);
    if (moved)
        menu_play_sound_cue(MENU_SOUND_CURSOR);
    return moved;
}
