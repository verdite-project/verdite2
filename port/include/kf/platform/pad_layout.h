#ifndef KF_PLATFORM_PAD_LAYOUT_H
#define KF_PLATFORM_PAD_LAYOUT_H

// The gamepad's buttons in the world while Shortcuts is on. In every scheme the
// D-pad swaps the hands and steps the hotkeys; the modern ones also move the
// swing, the cast and the hotkey. Only a real gamepad's buttons: the keyboard,
// the mouse and a stick that stands for the D-pad keep their meaning. main's
// PadLayout. Buttons are the console's pad bits, as PadRead reports them. No host
// calls, so it tests on its own.

#include <kf/platform/types.h>

#include <array>
#include <cstddef>

namespace kf {
enum class PadScheme : u8 {
    original,        // the game's own buttons, but for the D-pad
    modern,          // R1 swings, L1 casts, Square uses the current hotkey
    modern_triggers, // R2 swings, L2 casts, R1 is Cross, L1 uses the current hotkey
};

enum class ShortcutPress : u8 { swap_weapon, swap_spell, next_hotkey, previous_hotkey, use_hotkey, count };

// How many times each was pressed.
using PressCounts = std::array<int, static_cast<std::size_t>(ShortcutPress::count)>;

// Adds to counts what the buttons newly down stand for.
void count_presses(PadScheme scheme, u32 pressed, PressCounts &counts);
// The game's buttons, with those the gamepad holds taken out and put back as the
// scheme has them.
[[nodiscard]] u32 pad_in_scheme(PadScheme scheme, u32 buttons, u32 gamepad_held);
} // namespace kf

#endif // KF_PLATFORM_PAD_LAYOUT_H
