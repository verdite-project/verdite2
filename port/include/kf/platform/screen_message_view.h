#ifndef KF_PLATFORM_SCREEN_MESSAGE_VIEW_H
#define KF_PLATFORM_SCREEN_MESSAGE_VIEW_H

/* A screen message (kf/platform/screen_message.h) as GAME draws it: the port
   gives the lines, port/game/screen_message.cpp puts them in the frame.
   Plain C: GAME's freestanding code includes it. */

#ifdef __cplusplus
extern "C" {
#endif

enum { KF_SCREEN_MESSAGE_LINES = 3, KF_SCREEN_MESSAGE_COLUMNS = 41 };

struct KfScreenMessageView {
    int line_count;
    char lines[KF_SCREEN_MESSAGE_LINES][KF_SCREEN_MESSAGE_COLUMNS + 1];
};

/* What to show now, or null. */
const struct KfScreenMessageView *kf_screen_message_view(void);

#ifdef __cplusplus
}
#endif

#endif /* KF_PLATFORM_SCREEN_MESSAGE_VIEW_H */
