#ifndef KF_PLATFORM_SHORTCUT_HOOKS_H
#define KF_PLATFORM_SHORTCUT_HOOKS_H

/* Between GAME's half of Shortcuts (port/game/shortcuts.cpp, shortcut_cards.cpp)
   and the port's (kf/platform/shortcuts.h). Plain C: GAME's freestanding code
   includes it. Ids are the game's; KF_NOTHING is its "none". Game thread. */

#ifdef __cplusplus
extern "C" {
#endif

/* Also C. */
/* NOLINTBEGIN(modernize-use-using,modernize-redundant-void-arg) */
enum { KF_NOTHING = 0xff, KF_HOTKEYS = 5, KF_HAND_SLOTS = 2, KF_SPELLS = 20 };

typedef struct KfHeld {
    unsigned char spell, item;
} KfHeld;
/* What the game has equipped, and what it holds. */
typedef struct KfEquipped {
    unsigned char weapon, spell;
    KfHeld select; /* the game's own Select shortcut */
    int swinging;  /* a swing or a drawn bow holds a weapon swap back */
    const unsigned char *item_counts; /* by item id */
    int spell_costs[KF_SPELLS];
} KfEquipped;

/* Nonzero while Shortcuts is on. */
int kf_hook_shortcuts_on(void);
/* The player's buttons for this update, as the pad's scheme has them. */
unsigned int kf_hook_shortcut_pad(unsigned int buttons);

/* What this update's presses ask of the game. */
typedef struct KfShortcutTurn {
    int swaps_weapon, swaps_spell; /* nonzero: equip weapon, put spell out */
    unsigned char weapon, spell;
    int sounds[2], sound_count; /* the game's sound ids */
    int uses;                   /* nonzero: use held, as Select would */
    KfHeld held;
} KfShortcutTurn;
KfShortcutTurn kf_hook_shortcut_turn(const KfEquipped *equipped, int select_pressed);

/* What is being given a place, from the equipment pages. */
enum KfShortcutPage { KF_PAGE_WEAPON, KF_PAGE_SPELL, KF_PAGE_HOTKEY };
enum { KF_SHORTCUT_TEXT = 24 };
/* The page's title, and a place's name, as the menu font can write them. */
void kf_hook_shortcut_title(enum KfShortcutPage page, char text[KF_SHORTCUT_TEXT]);
void kf_hook_shortcut_place_name(enum KfShortcutPage page, int place, char text[KF_SHORTCUT_TEXT]);
/* Nonzero when the equipment page's Select row is to be called text instead. */
int kf_hook_shortcut_row_label(char text[KF_SHORTCUT_TEXT]);
/* What a place holds now. */
KfHeld kf_hook_shortcut_place_holds(enum KfShortcutPage page, int place, const KfEquipped *equipped);
/* picked goes in place. Nonzero: by the game's own setter, for it is the place the game knows. */
int kf_hook_shortcut_assign(enum KfShortcutPage page, int place, KfHeld picked, const KfEquipped *equipped);

/* The cards on the HUD. */
enum KfCard { KF_CARD_MAGIC, KF_CARD_HOTKEY, KF_CARD_WEAPON, KF_CARD_COUNT };
typedef struct KfCardContents {
    unsigned char model; /* the item whose model it shows */
    int level;           /* a spell's, 0: none */
    int count;           /* an item's, -1: none */
} KfCardContents;
/* What each shows now; asked once an update, and noticed. */
void kf_hook_cards(const KfEquipped *equipped, KfCardContents cards[KF_CARD_COUNT]);
/* In the console's pixels. */
typedef struct KfCardBox {
    int x, y, width, height;
} KfCardBox;
/* The cards are about to be drawn. */
void kf_hook_cards_drawn(void);
/* How many pixels a side card's frame is larger now. */
int kf_hook_card_grows(enum KfCard card);
enum KfCardPart { KF_CARD_FRAME, KF_CARD_CONTENTS };
/* The packets from first up to end are part of card. inside: they are cropped to it, unless null. */
void kf_hook_card_packets(const void *first, const void *end, enum KfCard card, enum KfCardPart part,
                          const KfCardBox *inside);
/* How a model stands in a card. */
typedef struct KfIconPose {
    short draw[3][3], light[3][3];
    int x, y;
} KfIconPose;
void kf_hook_card_pose(int item, const void *svectors, int count, const KfCardBox *inside, KfIconPose *pose);

/* A new game, or a death that starts one; a memory card save read, and written. */
void kf_hook_player_reset(void);
void kf_hook_card_read(int slot);
void kf_hook_card_written(int slot);

/* GAME's half: what the player has equipped and holds. */
KfEquipped kf_game_equipped(void);
/* At the start of the player's actions, and once Select's are done. */
void kf_game_shortcuts_update(void);
void kf_game_shortcuts_done(void);
/* Asks which place picked goes in. Nonzero: the game's own setter is to run. */
int kf_game_shortcut_assign(enum KfShortcutPage page, int spell, int item);
/* The equipment page's Select row, as its glyphs. */
void kf_game_shortcut_row_label(unsigned char *glyphs);
/* The cards, after the HUD they stand under. */
void kf_game_draw_shortcut_cards(void);

/* NOLINTEND(modernize-use-using,modernize-redundant-void-arg) */

#ifdef __cplusplus
}
#endif

#endif /* KF_PLATFORM_SHORTCUT_HOOKS_H */
