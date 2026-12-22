#ifndef KF_PLATFORM_MENU_POINTER_HOOKS_H
#define KF_PLATFORM_MENU_POINTER_HOOKS_H

/* The menu pointer (kf/platform/menu_pointer.h) as GAME's menus use it. No
   library headers: GAME's freestanding code includes it. Game thread. */

extern "C" {

/* The port's side: GAME's menu drawing says what it draws, in its own pixels.
   A frame, the widgets in it, each one's rows (by the index its cursor uses),
   and what it covers beside them. */
void kf_hook_menu_frame_begin();
void kf_hook_menu_frame_shown();
void kf_hook_menu_widget();
void kf_hook_menu_row(int row, int x, int y, int width, int height);
void kf_hook_menu_area(int x, int y, int width, int height);

/* The menu's pad read, told what the pad itself did. */
enum { KF_MENU_PAD_IDLE = 0, KF_MENU_PAD_MOVED = 1, KF_MENU_PAD_ANSWERED = 2 };
enum { KF_MENU_POINTER_NONE = 0, KF_MENU_POINTER_CONFIRM = 1, KF_MENU_POINTER_BACK = 2 };
struct KfMenuPointerRead {
    int row; /* where the cursor belongs; -1 leaves it */
    int press;
    int scroll; /* wheel notches, toward the list's top positive */
};
KfMenuPointerRead kf_hook_menu_pointer_read(int pad);

/* GAME's side (port/game/menu_pointer.cpp).
   The pad buttons the mouse stands for at this read, over what the pad holds:
   called once by the menu's pad read. */
unsigned kf_game_menu_pointer_buttons(unsigned held);
/* A menu's cursor over count rows, after the read: moved to the row pointed
   at, with the game's move sound and blink. */
int kf_game_menu_pointer_row(int cursor, int count);
/* The same for a scrolling list's three cursor bytes; the wheel turns its
   page. 1 when another entry is selected. */
struct KfMenuListCursor {
    unsigned char *scroll_offset, *selected_index, *cursor_row;
};
int kf_game_menu_pointer_list(KfMenuListCursor cursor, int count, int visible_rows);

}

#endif /* KF_PLATFORM_MENU_POINTER_HOOKS_H */
