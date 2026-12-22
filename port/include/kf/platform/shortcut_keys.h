#ifndef KF_PLATFORM_SHORTCUT_KEYS_H
#define KF_PLATFORM_SHORTCUT_KEYS_H

// The keyboard's keys for Shortcuts (controls.shortcut_keys): 1 or R swaps the
// weapon, 2 or T the spell, 3 and 4 step to the next and previous hotkey, and
// Backspace uses it, unless the player's lists name others. No host calls, so it
// tests on its own.

#include <kf/platform/key_bindings.h>
#include <kf/platform/pad_layout.h>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kf {
struct ShortcutKey {
    std::optional<ShortcutPress> press; // none: it uses hotkey, whichever is current
    int hotkey = 0;                     // from 0
    bool operator==(const ShortcutKey &) const = default;
};
// By SDL key name.
using ShortcutKeys = std::map<std::string, ShortcutKey, std::less<>>;

// "weapon", "spell", "next", "previous", "use", "hotkey1" to "hotkey5".
[[nodiscard]] bool shortcut_key_named(std::string_view name);
// The player's keys, then the defaults of what they left alone, but for a key they chose.
[[nodiscard]] ShortcutKeys shortcut_keys(const KeyLists &player);
// The keys of one of those names, as shortcut_keys has them.
[[nodiscard]] std::vector<std::string> shortcut_keys_for(const KeyLists &player, std::string_view name);
} // namespace kf

#endif // KF_PLATFORM_SHORTCUT_KEYS_H
