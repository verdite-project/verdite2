#ifndef KF_PLATFORM_MENU_FONT_H
#define KF_PLATFORM_MENU_FONT_H

/* GAME's menu label font as text: capitals, digits, the space and some marks;
   no lower case. Plain C: GAME's freestanding code includes it. */

enum { KF_MENU_GLYPH_NONE = -1, KF_MENU_GLYPH_SPACE = 0x7F, KF_MENU_GLYPH_END = 0xFF };

/* The code a menu string holds for c, or KF_MENU_GLYPH_NONE. */
static inline int kf_menu_glyph(char c) {
    static const char marks[] = ".,'-=/*#!"; /* 0x30 onward */
    int i;
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= '0' && c <= '9')
        return 0x20 + (c - '0');
    if (c == ' ')
        return KF_MENU_GLYPH_SPACE;
    if (c == '?')
        return 0x3A;
    for (i = 0; marks[i] != '\0'; i++)
        if (marks[i] == c)
            return 0x30 + i;
    return KF_MENU_GLYPH_NONE;
}

#endif /* KF_PLATFORM_MENU_FONT_H */
