#ifndef KF_PLATFORM_SETTINGS_PAGE_H
#define KF_PLATFORM_SETTINGS_PAGE_H

/* The port's settings as a page of the game's own menu, PORT SETTINGS in
   RETURN's place: Verdite2's SettingsPage, on the decomp. GAME's side
   (port/game/settings_page.cpp) runs the loop and draws with the game's menu
   routines; what is on the page and what a press does is asked here, over
   settings_rows.h. No library headers: GAME's freestanding code includes it. Game thread. */

extern "C" {

/* GAME's side: the page, until the player leaves it. From the in-game menu's
   loop, between its frames. */
void kf_game_settings_page();

/* The port's side. */
enum { KF_SETTINGS_ROWS = 7, KF_SETTINGS_TEXT = 24 };
struct KfSettingsRowView {
    char label[KF_SETTINGS_TEXT];
    char value[KF_SETTINGS_TEXT];
    int usable; /* 0: drawn dark */
};
struct KfSettingsPageView {
    char title[KF_SETTINGS_TEXT];
    int row_count, selected;
    KfSettingsRowView rows[KF_SETTINGS_ROWS];
};

void kf_settings_page_open();
void kf_settings_page_view(KfSettingsPageView *view);
void kf_settings_page_move_row(int delta);
void kf_settings_page_move_topic(int delta);
void kf_settings_page_select_row(int row);
/* The selected row's value a step back (-1) or on (1); 0 when it cannot change. */
int kf_settings_page_step(int direction);
/* The selected row opened, if it is one that opens a window: what was tried is
   put back first. 0 when it is a value. */
int kf_settings_page_open_row();
int kf_settings_page_changed(); /* something would be lost by leaving */
void kf_settings_page_save();
void kf_settings_page_discard();

}

#endif /* KF_PLATFORM_SETTINGS_PAGE_H */
