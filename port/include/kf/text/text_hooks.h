#ifndef KF_TEXT_TEXT_HOOKS_H
#define KF_TEXT_TEXT_HOOKS_H

/* The game's text routines and the port's lettering (kf/text/lettering.h).
   Plain C: GAME's freestanding code includes it. */

#ifdef __cplusplus
extern "C" {
#endif

/* A label GAME is about to draw: menu font cells to 0xFF, and its place. One of
   the menus' own labels (menu_window_layouts) is moved right by its leading
   spaces; anywhere else they are an indent. */
enum KfLabelSpaces { KF_LABEL_INDENT, KF_LABEL_ALIGN_RIGHT };
struct KfMenuLabel {
    const unsigned char *codes;
    short x, y;
    enum KfLabelSpaces spaces;
};
struct KfMenuLetter {
    short x, y; /* from the label's place */
    unsigned char u, v, width, height;
};
enum { KF_MENU_LETTERS = 96 };
/* The label's letters into letters; -1 to draw it the game's own way. */
int kf_hook_menu_label(const struct KfMenuLabel *label, struct KfMenuLetter *letters);

/* The box round a memory card message, by the message's first label: changed
   where the words in this language need another. */
struct KfMessageBox {
    int x, y, width, height;
};
void kf_hook_message_box(const struct KfMenuLabel *first, struct KfMessageBox *box);

/* Whether menu letters, digits and the short messages have a drop shadow, and
   whether signs and dialogue have. A menu letter's is this grey. */
int kf_hook_menu_shadow(void);
int kf_hook_picture_shadow(void);
enum { KF_MENU_SHADOW_GREY = 0x10 };

/* A message picture GAME has read, before it is uploaded. */
void kf_hook_message_picture(int archive, int entry, void *tim);
/* An image stream has filled video memory: the port's pages go over it. */
void kf_hook_text_pages_uploaded(void);

#ifdef __cplusplus
}
#endif

#endif /* KF_TEXT_TEXT_HOOKS_H */
