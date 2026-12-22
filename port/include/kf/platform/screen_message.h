#ifndef KF_PLATFORM_SCREEN_MESSAGE_H
#define KF_PLATFORM_SCREEN_MESSAGE_H

// The port's own short messages over the picture ("SLOT 0 LOADED"), in the
// game's menu font for a few seconds, in play and in the menus. The newest
// replaces the one before. Outside GAME (the title, the movies) there is no
// font to draw with: a message is only logged there.
//
// Game thread.

#include <string>

namespace kf {
// title is a word or two; text one sentence, drawn in capitals.
void screen_message(const std::string &title, const std::string &text);
}

#endif // KF_PLATFORM_SCREEN_MESSAGE_H
