#ifndef KF_PLATFORM_LOADOUT_H
#define KF_PLATFORM_LOADOUT_H

// What Shortcuts keeps beside the game's own equipment: the weapon and the
// attack spell each hand has put away, and hotkeys 2 to 5. What a hand has out
// is always what the game has equipped, and hotkey 1 is the game's own Select
// shortcut, so both are passed in. main's Hands and CardFiles. No host calls,
// so it tests on its own.

#include <kf/platform/types.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>

namespace kf {
inline constexpr u8 nothing_held = 0xff; // the game's own "none", of spells and items alike
inline constexpr int hotkey_count = 5;

// A spell or an item, never both.
struct Held {
    u8 spell = nothing_held;
    u8 item = nothing_held;
    [[nodiscard]] bool empty() const { return spell == nothing_held && item == nothing_held; }
    bool operator==(const Held &) const = default;
};

// Two slots, one of them out.
class Hand {
public:
    Hand() = default;
    Hand(int out, u8 away) : out_(out == 1 ? 1 : 0), away_(away) {}

    [[nodiscard]] int out() const { return out_; }
    [[nodiscard]] u8 away() const { return away_; }
    // What a slot (0 or 1) holds, given what the game has equipped.
    [[nodiscard]] u8 in_slot(int slot, u8 equipped) const { return slot == out_ ? equipped : away_; }

    // The other slot is out from now on: what the game is to equip, which may be
    // nothing. None when both slots are empty, and nothing changes.
    std::optional<u8> swap(u8 equipped);
    // id is picked for a slot. True when the game's own setter is to run, because
    // that slot is the one out.
    [[nodiscard]] bool assign(int slot, u8 id, u8 equipped);
    // What was put away is gone, or is what is out.
    void drop_away() { away_ = nothing_held; }

    bool operator==(const Hand &) const = default;

private:
    int out_ = 0;
    u8 away_ = nothing_held;
};

struct Loadout {
    Hand right, left;                     // weapons, attack spells
    std::array<Held, hotkey_count> hotkeys{}; // the first is the game's, and unused here
    int current = 0;                      // the hotkey Select uses

    // select: the game's own shortcut.
    [[nodiscard]] Held held(int hotkey, Held select) const;
    // Steps the current hotkey along those that hold something, back for a
    // negative count. False when no other does.
    bool step(int steps, Held select);
    // Anything a memory card save does not hold.
    [[nodiscard]] bool worth_keeping() const;

    bool operator==(const Loadout &) const = default;
};

// Beside each memory card save, in main's files: shortcuts_slotN.txt has a line
// "spell,item" for each of hotkeys 2 to 5, hands_slotN.txt the one line
// "rightOut,rightAway,leftOut,leftAway,hotkey"; -1 is nothing.
[[nodiscard]] std::string hotkeys_text(const Loadout &loadout);
[[nodiscard]] std::string hands_text(const Loadout &loadout);
// A line or number that cannot be used leaves its part empty.
[[nodiscard]] Loadout loadout_from(std::string_view hotkeys, std::string_view hands);
} // namespace kf

#endif // KF_PLATFORM_LOADOUT_H
