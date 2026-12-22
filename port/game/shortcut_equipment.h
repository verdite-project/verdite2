#ifndef KF_PORT_GAME_SHORTCUT_EQUIPMENT_H
#define KF_PORT_GAME_SHORTCUT_EQUIPMENT_H
// Between shortcuts.cpp and shortcut_cards.cpp, both compiled into GAME.
#include <kf/platform/shortcut_hooks.h>

// Reads the models the cards will show, so drawing them never waits for the disc.
extern "C" void kf_game_prepare_shortcut_cards(const KfEquipped *equipped);
#endif // KF_PORT_GAME_SHORTCUT_EQUIPMENT_H
