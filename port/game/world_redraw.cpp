// The world as GAME last drew it, drawn once more behind a menu (kf_game_redraw_world). Compiled
// into GAME like an original unit. What it changes the caller puts back.
#include <kf/platform/game_hooks.h>
#include <kf/platform/shortcut_hooks.h>
#include <kf/psx/libc.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/graphics.h>
#include <kf/game/map_cell.h>
#include <kf/game/menu.h>
#include <kf/game/notification_quad.h>
#include <kf/game/notify.h>
#include <kf/game/player.h>
#include <kf/game/pool.h>
#include <kf/game/render_mask.h>
#include <kf/game/render_model.h>
#include <psyq/sdk.h>
} // namespace kf_game

using namespace kf_game;

// render_game_frame's drawing, without what moves the world on: its messages, its compass's swing,
// its wait for the next picture.
extern "C" void kf_game_redraw_world(void) {
    auto &display = scene_display_sys.display_state;
    PrimitiveBuffer(&buffers)[DISPLAY_BUFFER_COUNT] = display.primitive_buffers;
    // A menu has made them smaller, to hold the screen after them.
    buffers[0].end = buffers[1].start = buffers[0].start + GAME_PRIMITIVE_BUFFER_BYTES;
    buffers[1].end = buffers[1].start + GAME_PRIMITIVE_BUFFER_BYTES;
    display_set_view_transform(NULL, NULL);
    build_camera_map_cell_layer_masks();
    display_begin_frame();
    kf_hook_scene_begin(&scene_display_sys.render_state.view_position, &scene_display_sys.render_state.view_rotation,
                        &scene_display_sys.render_state.view_matrix);
    render_player_weapon();
    render_active_model_rows();
    kf_game_draw_shortcut_cards();
    notification_draw();
    kf_hook_drawing(KF_DRAWN_MAP, 0, 0);
    render_map_cell_window();
    render_scene_and_update_resources();
    render_sliding_panel_primary();
    render_sliding_panel_secondary();
    render_color_overlay();
    render_accumulated_color_overlay();
    DrawOTag(display.ordering_table + (GAME_ORDERING_TABLE_LENGTH - 1));
}
