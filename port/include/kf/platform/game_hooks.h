#ifndef KF_PLATFORM_GAME_HOOKS_H
#define KF_PLATFORM_GAME_HOOKS_H

// Calls from the original game code into the port. Each call site is a line
// in patches/; the functions are C so the game's namespaces do not matter.

#ifdef __cplusplus
extern "C" {
#endif

// GAME's main loop, before each update: where the game itself may reload an
// area, so requests that reload one run here.
void kf_hook_game_between_updates(void);

// GAME's main loop enters a stage of its update: for the profiler (kf/platform/profiler.h).
enum KfStage {
    KF_STAGE_OBJECTS,
    KF_STAGE_PLAYER, // and the menus, which run inside its update
    KF_STAGE_CREATURES,
    KF_STAGE_EFFECTS,
    KF_STAGE_AREA,
    KF_STAGE_SOUND_AND_DISC,
    KF_STAGE_DRAWING
};
void kf_hook_stage(enum KfStage stage);

// The player update's steered velocities (player_update_camera_rotation,
// player_update_horizontal_motion), signed as its buttons push them.
enum KfPlayerAxis {
    KF_PLAYER_AXIS_FORWARD, // Up
    KF_PLAYER_AXIS_STRAFE,  // R1, right
    KF_PLAYER_AXIS_TURN,    // Left
    KF_PLAYER_AXIS_PITCH    // R2, looks up
};
// The axis's velocity from the analog sticks into *velocity, from its value
// now, the most the D-pad reaches (limit) and its change per update (step).
// Returns 0, leaving *velocity alone, while the stick is centred: the game's
// own D-pad branches run then.
int kf_hook_player_axis(enum KfPlayerAxis axis, int limit, int step, int *velocity);

// The death sequence, each update once its animation is over and before the
// fade: nonzero holds it there (the port will reload the last save), 0 lets
// the game go on to its own revival or new game.
int kf_hook_player_death_hold(void);

// The debug tools (kf/platform/debug_tools.h). A change to the player's HP: what
// it becomes (a loss is nothing while invincible). Whether the player may die.
int kf_hook_player_hp_change(int delta);
int kf_hook_player_may_die(void);
// The distance to the player that a creature chooses its behaviour by.
int kf_hook_enemy_player_distance(int distance);
// This update's walk or turn limit.
int kf_hook_player_step_limit(int limit);
// The player's ratings were just worked out again.
void kf_hook_combat_stats_reworked(void);
// The player has moved and their view is composed; the map has not yet noted
// where they stand.
void kf_hook_player_updated(void);

// The hit flash (kf/platform/hit_flash.h). A creature slot about to be drawn (or
// passed over), whether it is awake, and its HP; the last slot is done; a world
// model's light is set and it is about to be drawn; an area's creatures were
// put in the slots.
void kf_hook_creature_seen(int slot, int live, int health);
void kf_hook_creatures_drawn(void);
void kf_hook_world_model_lit(void);
void kf_hook_creatures_loaded(void);

// Gold picked up without a press (kf/platform/gold_pickup.h): GAME's side, at
// the end of the player's update, and whether the player has it on.
void kf_game_gold_pick_up(void);
int kf_hook_gold_without_press(void);

// Widescreen: the console columns the picture adds each side of the original
// 320 (0 at 4:3). Full-screen overlays reach -margin .. 320 + margin.
int kf_hook_picture_margin(void);
// A map face's place in the ordering table: past its end, the last but one with a long view (the
// last is the sky's), else as it is, and the game drops it.
int kf_hook_far_depth(int depth);
// The map cells a wide or long view (graphics.render_distance) adds to the game's window of them
// (kf/platform/far_cells.h). Lengths are in cells; the cone is the one the window was made from.
enum { KF_VIEW_WINDOW_SIDE = 24, KF_CELL_SEE_THROUGH = 4 };
struct KfFarView {
    float eye_x, eye_z, forward_x, forward_z;
    float near_depth, far_depth, near_half, far_half;
    float pitch_sine;            // how far the view looks up or down
    const unsigned char *window; // the game's masks, rows of z
    int window_x, window_z;      // the map cell of the first
    unsigned char eye_layer;     // the layer bit the eye is in
    int (*layers)(int x, int z); // the layers standing in a cell, and KF_CELL_SEE_THROUGH
};
void kf_hook_find_far_cells(const struct KfFarView *view);
// The found cells by index, their mask 0 past the last; the masks at a cell or within radius of it.
int kf_hook_far_cell(int index, int *x, int *z);
unsigned char kf_hook_far_cell_mask(int x, int z, int radius);
// The same for the cells the view can turn to before the next update (none unless pictures are
// drawn between updates), and those the water shows (none unless it mirrors). They are for the picture alone: nothing they show may change the game.
int kf_hook_turned_cell(int index, int *x, int *z);
unsigned char kf_hook_turned_cell_mask(int x, int z, int radius);
// The game's side, in port/game/far_cells.cpp: found once the
// game has made its window, from the cone it made it with; drawn after the window's; and
// their layers at a cell or within radius of it, and those of the cells the view can turn to.
void kf_game_find_far_cells(const short *shape, int sine, int cosine);
void kf_game_draw_far_cells(void);
unsigned char kf_game_far_cell_mask(int x, int z, int radius);
unsigned char kf_game_turned_cell_mask(int x, int z, int radius);

// Widescreen, with the HUD at the edges: how far a HUD model at screen column
// x moves out, away from the centre column, to keep its place against the
// picture's edge. The HUD models (render_active_model_rows) are drawn without
// perspective, their x translation a screen column. 0 at 4:3 or with
// display.hud_at_edges off.
int kf_hook_hud_shift(int x);

// What the drawing packets leave out of the world's picture (runtime's
// scene_recorder.h). The world's picture begins, seen from this VECTOR and
// SVECTOR of angles through this MATRIX.
void kf_hook_scene_begin(const void *position, const void *rotation, const void *view);
// What is drawn from here on: things that have slots by their slot and the model in it.
// A new picture starts at KF_DRAWN_VIEW, what moves with the view.
enum KfDrawn {
    KF_DRAWN_VIEW,
    KF_DRAWN_SKY,
    KF_DRAWN_MAP,
    KF_DRAWN_CREATURE,
    KF_DRAWN_OBJECT,
    KF_DRAWN_EFFECT,
    KF_DRAWN_PLACED,
    KF_DRAWN_WEAPON, // these two move with the view, too
    KF_DRAWN_HUD
};
void kf_hook_drawing(enum KfDrawn what, int slot, int model);
// A map tile's light record, or none (record null): the record, its colour matrix (a MATRIX's m),
// back colour and fog (what fog_set_near takes).
struct KfTileLight {
    const void *record;
    const void *color_matrix;
    unsigned char ambient[3];
    unsigned short fog_near;
};
// Whether tiles blend their light and fog with those around them (graphics.even_fog); then
// the tile about to be drawn: the nine lights around it, its own in the middle, x along a row and z
// down in its model space, and whether it is one of the near tiles, whose fog has one curve.
int kf_hook_blends_tiles(void);
// Where the tile stands: its cell, height (world units, y down) and quarter turns. Told before kf_hook_tile.
void kf_hook_tile_place(int cell_x, int height, int cell_z, int quarter_turns);
void kf_hook_tile(const struct KfTileLight *around, int near_tile);
// A model's count vertices (SVECTOR), about to be projected, and how the
// library's depth cue is bent into its fog; or placed on the screen without a
// projection, each at its place in projected, stride bytes apart.
enum KfFogCurve { KF_FOG_NONE, KF_FOG_BENT, KF_FOG_SHIFTED };
void kf_hook_vertices(const void *vertices, int count, enum KfFogCurve fog);
void kf_hook_vertices_on_screen(const void *vertices, int count, const void *projected, int stride);
// Whether the face with these projected corners (ScreenVertex; d null: a triangle), or the polygon the
// library last cut, turns its back to the eye. The game's own test takes the first three corners
// (xy0..2) on whole pixels, which loses the faces that are thin there.
int kf_hook_face_away(const void *a, const void *b, const void *c, const void *d);
int kf_hook_clipped_face_away(int xy0, int xy1, int xy2);
// A model face's place in the ordering table, below 0: not drawn. The game leaves out what is
// at the camera or behind it, which the view may turn to before the next update.
int kf_hook_model_depth(int depth, int bias);
// A packet was queued, its corners the vertices projected to these places (d
// null: a triangle).
void kf_hook_face(const void *packet, const void *a, const void *b, const void *c, const void *d);
// One of the triangles of the polygon the library last cut, lit as *shade (CVECTOR).
void kf_hook_clipped_face(const void *packet, int first, const void *shade);

// A creature's turn at the player (actor_turn_toward_angle, its target within
// a few units of the player's bearing): the top speed and acceleration it turns
// with instead (kf/platform/enemy_turn.h).
int kf_hook_enemy_turn_speed(int max_speed);

// GAME moved a texture this many rows down, wrapped, in its rectangle of video memory (words).
void kf_hook_texture_scrolled(int x, int y, int width, int height, int rows);

// The map's textured faces as they stand in the world, each given to visit with context
// (port/game/map_faces.cpp), and a number that is another when the map is. 0: there is no map.
struct KfMapFace {
    int corners[4][3];       // world units, y down; a quad's as (0, 1, 2) and (1, 3, 2)
    unsigned char uv[4][2];
    unsigned short tpage, clut;
    unsigned char count;     // 3 or 4
    unsigned char see_through;
};
unsigned long long kf_game_map_stamp(void);
void kf_game_each_map_face(void (*visit)(const struct KfMapFace *face, void *context), void *context);

// An effect's looks: its model, the part of it shown and how it is drawn, as its record has them.
struct KfEffectLooks {
    unsigned char model, clip, render_mode;
};
// An effect is about to be drawn here in the world: a spell, an arrow, smoke.
void kf_hook_effect_seen(struct KfEffectLooks looks, int x, int y, int z);
// A textured face of an effect's model.
struct KfEffectFace {
    unsigned char uv[4][2];
    unsigned short tpage, clut; // the page's blending is what it is drawn with
    unsigned char count;        // 3 or 4
    unsigned char see_through;
};
// Each given to visit with context (port/game/effect_faces.cpp). Zero: the model is not loaded.
int kf_game_each_effect_face(struct KfEffectLooks looks, void (*visit)(const struct KfEffectFace *face, void *context),
                             void *context);

// Vertical blanks a world update takes: 4, 15 updates a second (docs/verdite-port.md, "Frame rate").
int kf_hook_update_vblanks(void);
// GAME's start: nonzero skips its NEW and LOAD menu, as if NEW were chosen,
// because a save state is about to be loaded (kf/platform/save_states.h).
int kf_hook_skip_start_menu(void);
// The memory card's save was written or read, by the player's choice.
void kf_hook_card_used(void);
// The port's own message, drawn into a frame about to be shown, GAME's side
// (port/game/screen_message.cpp).
enum KfMessagePlace {
    KF_MESSAGE_IN_PLAY, // under the HP panel
    KF_MESSAGE_IN_MENU  // under the menu's boxes
};
void kf_game_draw_screen_message(enum KfMessagePlace place);

// A program's final idle spin (END.EXE after the ending movies): waits for
// a frame, so the last picture stays presented and the window answers.
void kf_hook_program_idle(void);

// Cursor memory (kf/platform/cursor_memory.h): a menu page's list cursor.
enum { KF_MENU_PAGE_ITEMS = 0, KF_MENU_PAGE_MAGIC = 1 };
typedef struct KfMenuCursor {
    unsigned char visible_rows;
    unsigned char selected_index;
    unsigned char scroll_offset;
    unsigned char cursor_row;
} KfMenuCursor;
// Where the page's list of count ids opens; the cursor is left alone when
// cursor memory is off.
void kf_hook_menu_cursor_place(int page, const unsigned char *ids, int count, KfMenuCursor *cursor);
// The page's highlighted id and its row, after a step of the list.
void kf_hook_menu_cursor_record(int page, int id, int row);
// Where an Equipment sub menu's list opens: on id (what is equipped), or left
// alone when it is not in the list or cursor memory is off.
void kf_hook_menu_cursor_place_on(int id, const unsigned char *ids, int count, KfMenuCursor *cursor);

// Conversations (kf/platform/conversation.h). A talk begins; a line (a
// transition image) closed with these buttons down; whether the talk goes on
// to the NPC's next line now (once per Interact); whether the NPC keeps its
// talking pose until then; whether the conversation was ended with Cancel,
// which is also the menu button, and the menu is to stay closed.
void kf_hook_talk_begin(void);
void kf_hook_talk_line_closed(unsigned int buttons, unsigned int interact_mask, unsigned int cancel_mask);
int kf_hook_talk_next_line(void);
int kf_hook_talk_keeps_pose(void);
int kf_hook_talk_ended_by_cancel(void);

// An item turned by hand (kf/platform/item_turn.h). While holding, yaw_step
// replaces the game's spin; tilt is about the camera's right.
struct KfItemTurn {
    int holding;
    int yaw_step;
    int tilt;
};
// The menu's item preview, asked each time it is drawn; tilt is added to the
// drawn x angle.
struct KfItemTurn kf_hook_item_preview_turn(int item);
// Once its model is drawn: GAME finds its place (port/game/preview_box.cpp) and
// tells the port, in the game's pixels.
void kf_game_preview_drawn(void);
void kf_hook_item_preview_drawn(int x, int y, int width, int height);
// The item held up on pickup (event_map_object_interact): it begins, each frame
// it is held, each frame of its way back, and it is put away.
void kf_hook_held_item_begin(void);
struct KfItemTurn kf_hook_held_item_turn(void);
void kf_hook_held_item_returning(void);
void kf_hook_held_item_end(void);
// The held item's drawn angles, tipped for a camera facing view_yaw.
void kf_hook_held_item_tip(int view_yaw, short *x, short *y, short *z);
// GAME's side (port/game/held_item.cpp): which map object is held up (null:
// none) and how far its middle has come to the centre of the view, 0 to 4096;
// whether object is the one held up, its angles then tipped; and the place, a
// VECTOR, that one is drawn at.
void kf_game_held_item_show(const void *object, int centred_q12);
int kf_game_held_item_pose(const void *object, int asset_index, short *x, short *y, short *z);
const void *kf_game_held_item_position(void);

// The gear comparison, GAME's side (port/game/gear_compare.cpp,
// kf/platform/gear_compare.h): the equipment page's category while it is open
// (-1 after), and the panel drawn beside the prompt for this list and item.
void kf_game_gear_compare_category(int category);
void kf_game_gear_compare_draw(int render_mode, int item);
int kf_hook_enemy_turn_acceleration(int acceleration);

// Creatures tracking the player while standing, GAME's side
// (port/game/enemy_track.cpp): every creature turn reported, whether it was at
// the player; and, between updates, each creature that has chased, and neither
// turned nor moved in the update, turned at the player at speed (0: none).
void kf_game_enemy_turned(const void *actor, int at_player);
void kf_game_enemy_track(int speed);

// Positional sound effects (kf/audio/positional.h). A sound keyed on between
// begin and end plays from this place: its world position, the volume before
// distance, the distance it fades to nothing at, and whether it is on the other
// half of a stacked map from the player.
void kf_hook_spatial_sound_begin(int x, int y, int z, int volume, int fade_distance, int other_layer);
void kf_hook_spatial_sound_end(void);
// The listener's place and yaw, once an update.
void kf_hook_listener_moved(int x, int y, int z, int yaw);

// A menu's picture is about to be shown. If the look of the picture was changed in it, the world
// behind it is drawn again.
void kf_hook_menu_showing(void);
// The world as last drawn, into one more picture (port/game/world_redraw.cpp).
void kf_game_redraw_world(void);
// Nonzero while it is: nothing is to be heard or loaded for it.
int kf_hook_redrawing(void);
// Vertical blanks each step of a message's fade is shown for: 1, or more to slow it (gameplay.message_fade).
int kf_hook_message_fade_vblanks(void);

#ifdef __cplusplus
}
#endif

#endif // KF_PLATFORM_GAME_HOOKS_H
