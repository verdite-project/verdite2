// GAME's half of the port's screen messages (kf/platform/screen_message.h):
// drawn into each frame with the menu's font as the frame is shown. Compiled
// into GAME like an original unit.
#include <kf/psx/libc.h>
#include <kf/platform/game_hooks.h>
#include <kf/platform/menu_font.h>
#include <kf/platform/screen_message_view.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/game.h>
#include <kf/game/graphics.h>
#include <kf/game/menu.h>

#include "frame_sprites.h"

namespace screen_message {
constexpr s32 left_x = 16, line_height = 12;
constexpr s32 play_top_y = 62, menu_bottom_y = 238;
constexpr s32 cell_width = 8; // the font's; a letter's place is MENU_GLYPH_ADVANCE wide
constexpr frame_sprites::Colour lettering = {128, 128, 128}, shadow = {0, 0, 0};

void draw_line(const char *line, s32 x, s32 y, frame_sprites::Colour colour) {
    const MenuSpriteDef &font = menu_sprite_defs[MENU_SPRITE_GLYPH_ATLAS];
    for (; *line != '\0'; line++, x += MENU_GLYPH_ADVANCE) {
        const int glyph = kf_menu_glyph(*line);
        if (glyph == KF_MENU_GLYPH_NONE || glyph == KF_MENU_GLYPH_SPACE)
            continue;
        const frame_sprites::Texels texels = {font.tpage, font.clut,
                                              static_cast<u8>(glyph % MENU_FONT_COLUMNS * cell_width),
                                              static_cast<u8>(glyph / MENU_FONT_COLUMNS * MENU_FONT_CELL_HEIGHT)};
        frame_sprites::add(texels, x, y, font.width, font.height, colour);
    }
}
} // namespace screen_message
} // namespace kf_game

using namespace kf_game;

extern "C" void kf_game_draw_screen_message(KfMessagePlace place) {
    using namespace screen_message;
    const KfScreenMessageView *view = kf_screen_message_view();
    if (view == nullptr || !frame_sprites::room_for(2 * view->line_count * KF_SCREEN_MESSAGE_COLUMNS))
        return;
    const s32 top_y = place == KF_MESSAGE_IN_MENU ? menu_bottom_y - view->line_count * line_height : play_top_y;
    for (s32 i = 0; i < view->line_count; i++) {
        const s32 y = top_y + i * line_height;
        draw_line(view->lines[i], left_x, y, lettering);
        draw_line(view->lines[i], left_x + 1, y + 1, shadow);
    }
}
