#include <kf/platform/pad_layout.h>

#include <span>

namespace kf {
namespace {
enum Button : u32 {
    l2 = 0x0001, r2 = 0x0002, l1 = 0x0004, r1 = 0x0008,
    triangle = 0x0010, cross = 0x0040, square = 0x0080,
    up = 0x1000, right = 0x2000, down = 0x4000, left = 0x8000,
};
struct Meaning {
    u32 button;
    ShortcutPress press;
};
struct StandsFor {
    u32 button, game_button;
};
struct Layout {
    std::span<const Meaning> presses;
    u32 taken; // never the game's, in the world
    std::span<const StandsFor> given;
};

constexpr u32 dpad = up | down | left | right;
constexpr std::array<Meaning, 4> dpad_presses = {{{right, ShortcutPress::swap_weapon},
                                                  {left, ShortcutPress::swap_spell},
                                                  {down, ShortcutPress::next_hotkey},
                                                  {up, ShortcutPress::previous_hotkey}}};
constexpr std::array<Meaning, 5> modern_presses = {
    {dpad_presses[0], dpad_presses[1], dpad_presses[2], dpad_presses[3], {square, ShortcutPress::use_hotkey}}};
constexpr std::array<Meaning, 5> trigger_presses = {
    {dpad_presses[0], dpad_presses[1], dpad_presses[2], dpad_presses[3], {l1, ShortcutPress::use_hotkey}}};
constexpr u32 modern_taken = dpad | square | l1 | r1 | l2 | r2;
constexpr std::array<StandsFor, 2> modern_given = {{{r1, square}, {l1, triangle}}};
constexpr std::array<StandsFor, 3> trigger_given = {{{r2, square}, {l2, triangle}, {r1, cross}}};

Layout layout_of(PadScheme scheme) {
    switch (scheme) {
    case PadScheme::modern: return {modern_presses, modern_taken, modern_given};
    case PadScheme::modern_triggers: return {trigger_presses, modern_taken | triangle, trigger_given};
    case PadScheme::original: break;
    }
    return {dpad_presses, dpad, {}};
}
} // namespace

void count_presses(PadScheme scheme, u32 pressed, PressCounts &counts) {
    for (const Meaning &meaning : layout_of(scheme).presses)
        if ((pressed & meaning.button) != 0)
            ++counts[static_cast<std::size_t>(meaning.press)];
}

u32 pad_in_scheme(PadScheme scheme, u32 buttons, u32 gamepad_held) {
    const Layout layout = layout_of(scheme);
    buttons &= ~(gamepad_held & layout.taken);
    for (const StandsFor &given : layout.given)
        if ((gamepad_held & given.button) != 0)
            buttons |= given.game_button;
    return buttons;
}
} // namespace kf
