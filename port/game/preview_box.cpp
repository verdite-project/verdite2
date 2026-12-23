// Where the menu's item preview is on screen, for the mouse to take hold of
// (kf/platform/preview_drag.h). Compiled into GAME like an original unit.
#include <kf/psx/libc.h>
#include <kf/platform/game_hooks.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/game.h>
#include <kf/game/graphics.h>
} // namespace kf_game

using namespace kf_game;

// Straight after menu_render_item_model, whose projected vertices these are.
extern "C" void kf_game_preview_drawn(void) {
    const s32 count = tmd_get_object(0)->vertex_count;
    if (count <= 0)
        return;
    const ScreenVertex *vertex = scene_display_sys.tmd_projected_vertices;
    s32 left = vertex->x, right = left, top = vertex->y, bottom = top;
    for (s32 i = 1; i < count; ++i) {
        const s32 x = vertex[i].x, y = vertex[i].y;
        left = x < left ? x : left;
        right = x > right ? x : right;
        top = y < top ? y : top;
        bottom = y > bottom ? y : bottom;
    }
    kf_hook_item_preview_drawn(left, top, right - left, bottom - top);
}
