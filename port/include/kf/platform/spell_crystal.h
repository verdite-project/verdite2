#ifndef KF_PLATFORM_SPELL_CRYSTAL_H
#define KF_PLATFORM_SPELL_CRYSTAL_H

// A spell as a crystal and a level: the game has no model for a spell, so its card
// shows the crystal of its element and its rank among that element's spells, the
// cheapest first. The game keeps no element for a spell; this table is main's
// reading of the names (SpellCrystals).

#include <kf/platform/types.h>

#include <array>
#include <cstddef>
#include <optional>

namespace kf {
inline constexpr std::size_t spell_count = 20;
struct SpellCrystal {
    u8 item;   // the crystal's item id
    int level; // from 1
};
// None for an id that is no spell's.
[[nodiscard]] std::optional<SpellCrystal> spell_crystal(u8 spell, const std::array<int, spell_count> &mp_costs);
} // namespace kf

#endif // KF_PLATFORM_SPELL_CRYSTAL_H
