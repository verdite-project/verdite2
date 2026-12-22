// GAME's half of the settings page (kf/platform/settings_page.h). Compiled
// into GAME like an original unit, so the page is drawn, stepped and heard as
// the game's own menus are.
#include <kf/psx/libc.h>
#include <kf/platform/menu_font.h>
#include <kf/platform/menu_pointer_hooks.h>
#include <kf/platform/settings_page.h>
#include <kf/text/text_hooks.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/audio.h>
#include <kf/game/card.h>
#include <kf/game/game.h>
#include <kf/game/graphics.h>
#include <kf/game/menu.h>

namespace settings_page {
// The menu's own places: a window's title, its rows under it, the OPTION
// page's value column, and the save prompts' answers.
constexpr s32 title_x = 17, title_y = 19;
constexpr s32 row_x = 31, first_row_y = 45, row_step = 26;
constexpr s32 value_x = 180;
constexpr s32 answer_x = 98, first_answer_y = 94;
constexpr s32 frames_per_read = 2; // the menu's loops draw both display buffers for each read
constexpr u8 dark = 0x38;          // a row that cannot change; the game's text is 104

enum Answer { ANSWER_SAVE = 0, ANSWER_DISCARD = 1, ANSWER_RETURN = 2, ANSWER_COUNT = 3 };
const char *const answer_labels[ANSWER_COUNT] = {"SAVE CHANGES", "DISCARD CHANGES", "RETURN"};

MenuGlyphString string_at(s32 x, s32 y, const char *text) {
    MenuGlyphString string;
    s32 length = 0;
    string.position.x = static_cast<s16>(x);
    string.position.y = static_cast<s16>(y);
    for (; text[length] != '\0' && length < MENU_GLYPHS_PER_ROW - 1; length++) {
        const int glyph = kf_menu_glyph(text[length]);
        string.glyphs.codes[length] = static_cast<u8>(glyph == KF_MENU_GLYPH_NONE ? KF_MENU_GLYPH_SPACE : glyph);
    }
    string.glyphs.codes[length] = MENU_TEXT_END;
    return string;
}

void draw_text(const MenuGlyphString &string) {
    menu_draw_string(&menu_sprite_defs[MENU_SPRITE_GLYPH_ATLAS], &string);
}

// The string's letters, already in the frame's primitives, made darker.
void draw_text_dark(const MenuGlyphString &string) {
    POLY_FT4 *letter = reinterpret_cast<POLY_FT4 *>(scene_display_sys.display_state.primitive_buffer->cursor);
    draw_text(string);
    const POLY_FT4 *end = reinterpret_cast<POLY_FT4 *>(scene_display_sys.display_state.primitive_buffer->cursor);
    for (; letter < end; letter++)
        if (letter->r0 != KF_MENU_SHADOW_GREY) // its shadow is dark already
            setRGB0(letter, dark, dark, dark);
}

void draw_box(const MenuGlyphString &string) {
    menu_blit_sprite_translucent(&menu_sprite_defs[MENU_SPRITE_PANEL_BACKGROUND], &string.position);
}

// A row's box, which the mouse can point at.
void draw_row_box(s32 row, const MenuGlyphString &string) {
    const MenuSpriteDef &box = menu_sprite_defs[MENU_SPRITE_PANEL_BACKGROUND];
    draw_box(string);
    kf_hook_menu_row(row, string.position.x - MENU_TRANSLUCENT_SPRITE_OFFSET,
                     string.position.y - MENU_TRANSLUCENT_SPRITE_OFFSET, box.width, box.height);
}

void draw_cursor(const MenuGlyphString &string) {
    menu_blit_sprite(&menu_sprite_defs[MENU_SPRITE_SELECTION_CURSOR], &string.position);
}

void draw_page(const KfSettingsPageView &view) {
    const MenuGlyphString title = string_at(title_x, title_y, view.title);
    kf_hook_menu_widget();
    kf_hook_menu_area(0, 0, DISPLAY_WIDTH, first_row_y + view.row_count * row_step); // values and title
    draw_box(title);
    draw_text(title);
    for (s32 i = 0; i < view.row_count; i++) {
        const KfSettingsRowView &row = view.rows[i];
        const s32 y = first_row_y + i * row_step;
        const MenuGlyphString label = string_at(row_x, y, row.label);
        const MenuGlyphString value = string_at(value_x, y, row.value);
        draw_row_box(i, label);
        if (i == view.selected)
            draw_cursor(label);
        if (row.usable != 0) {
            draw_text(label);
            draw_text(value);
        } else {
            draw_text_dark(label);
            draw_text_dark(value);
        }
    }
}

void show_page() {
    KfSettingsPageView view;
    kf_settings_page_view(&view);
    for (s32 frame = 0; frame < frames_per_read; frame++) {
        menu_frame_begin();
        draw_page(view);
        menu_present_frame();
    }
}

void show_question(s32 cursor) {
    for (s32 frame = 0; frame < frames_per_read; frame++) {
        menu_frame_begin();
        kf_hook_menu_widget();
        for (s32 i = 0; i < ANSWER_COUNT; i++) {
            const MenuGlyphString label = string_at(answer_x, first_answer_y + i * row_step, answer_labels[i]);
            draw_row_box(i, label);
            if (i == cursor)
                draw_cursor(label);
            draw_text(label);
        }
        menu_present_frame();
    }
}

// Leaving with changes: the game's own chooser over the three answers.
Answer ask() {
    s32 cursor = 0;
    s32 selection = MENU_SELECTION_NONE;
    s32 outcome = MENU_RESULT_PENDING;
    b32 confirmed = FALSE;
    input_wait_release();
    for (;;) {
        cursor = menu_poll_choice_input(cursor, ANSWER_RETURN, &selection, &confirmed, &outcome);
        if (outcome != MENU_RESULT_PENDING) // RETURN, or backed out
            return ANSWER_RETURN;
        if (confirmed == TRUE)
            return static_cast<Answer>(selection);
        show_question(cursor);
    }
}

void moved() {
    menu_cursor_animation_direction = MENU_CURSOR_ANIMATION_FORWARD;
    menu_play_sound_cue(MENU_SOUND_CURSOR);
}

// After a read of the pad: the row the mouse is over.
void point_at_row() {
    KfSettingsPageView view;
    kf_settings_page_view(&view);
    kf_settings_page_select_row(kf_game_menu_pointer_row(view.selected, view.row_count));
}

// Whether the page closes: at once with nothing changed, else as answered.
bool leave() {
    menu_play_sound_cue(MENU_SOUND_CANCEL);
    if (kf_settings_page_changed() == 0)
        return true;
    switch (ask()) {
    case ANSWER_SAVE: kf_settings_page_save(); return true;
    case ANSWER_DISCARD: kf_settings_page_discard(); return true;
    default: break;
    }
    input_wait_release(); // the button that answered is not a press on the page
    return false;
}

// One read of the pad; false once the page is left.
bool take_input(u32 buttons) {
    if (buttons & pad_move_forward_mask) {
        kf_settings_page_move_row(-1);
        moved();
    } else if (buttons & pad_move_back_mask) {
        kf_settings_page_move_row(1);
        moved();
    } else if (buttons & (pad_strafe_left_mask | pad_strafe_right_mask)) {
        kf_settings_page_move_topic((buttons & pad_strafe_right_mask) ? 1 : -1);
        moved();
    } else if (buttons & (pad_action_mask | pad_turn_right_mask | pad_turn_left_mask)) {
        const bool opened = (buttons & pad_action_mask) != 0 && kf_settings_page_open_row() != 0;
        if (opened || kf_settings_page_step((buttons & pad_turn_left_mask) ? -1 : 1) != 0)
            menu_play_sound_cue(MENU_SOUND_CONFIRM);
    } else if (buttons & (pad_menu_mask | pad_start_mask)) {
        return !leave();
    }
    return true;
}
} // namespace settings_page
} // namespace kf_game

using namespace kf_game;

extern "C" void kf_game_settings_page(void) {
    using namespace settings_page;
    u32 buttons;
    kf_settings_page_open();
    input_wait_release();
    do {
        show_page();
        input_wait_brief_release();
        buttons = input_read_mark_active();
        point_at_row();
    } while (take_input(buttons));
    input_wait_release(); // so the button that left does not close the menu
}
