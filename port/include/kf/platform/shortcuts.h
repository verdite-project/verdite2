#ifndef KF_PLATFORM_SHORTCUTS_H
#define KF_PLATFORM_SHORTCUTS_H

// Shortcuts (gameplay.shortcuts, off as on main): the right hand holds two
// weapons and the left two attack spells, swapped by a press, and five hotkeys
// hold an item or a spell each. What is out is always the game's own equipment;
// the rest is a Loadout, kept beside each memory card save and in save states.
// Three cards bottom left show it. main's Shortcuts: docs/verdite-port.md.
//
// Game thread.

#include <kf/platform/cross_look.h>
#include <kf/platform/loadout.h>
#include <kf/platform/pad_layout.h>
#include <kf/platform/save_states.h>
#include <kf/platform/shortcut_keys.h>

#include <string>
#include <string_view>

namespace kf {
struct ShortcutOptions {
    bool enabled = false;                    // gameplay.shortcuts
    PadScheme pad = PadScheme::original;     // gameplay.shortcuts_pad
    bool key_labels = true;                  // gameplay.shortcuts_labels: the menus name keys, or plain numbers
    bool fades = true;                       // gameplay.shortcuts_fade: the cards, when idle
    KeyLists keys;                           // controls.shortcut_keys, (kf/platform/shortcut_keys.h)
    bool operator==(const ShortcutOptions &) const = default;
};
void shortcuts_set_options(const ShortcutOptions &options);
// Whether both sticks move and look whatever the player chose: a modern pad has no shoulders left for it.
[[nodiscard]] bool shortcuts_need_both_sticks(const ShortcutOptions &options);

// At start: the folder the memory card files are in, with its separator.
void shortcuts_start(const std::string &card_folder);
extern const StateCompanion shortcuts_in_states;

// An SDL key name went down. True when it is a shortcut's now, and no pad button's.
[[nodiscard]] bool shortcuts_key_down(std::string_view key);
// The gamepad's real buttons, as pad bits, after any of them changed.
void shortcuts_pad_held(u32 buttons);

// How card, or the frame round it, looks now.
[[nodiscard]] CardLook shortcuts_contents_look(Card card);
[[nodiscard]] CardLook shortcuts_frame_look(Card card);

// ---- the agent
void shortcuts_press(ShortcutPress press);
[[nodiscard]] const Loadout &shortcuts_loadout();
void shortcuts_put(const Loadout &loadout);
} // namespace kf

#endif // KF_PLATFORM_SHORTCUTS_H
