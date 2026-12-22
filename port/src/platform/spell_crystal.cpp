#include <kf/platform/spell_crystal.h>

namespace kf {
namespace {
enum Crystal : u8 { fire = 90, water, earth, wind, light, dark };
constexpr std::array<Crystal, spell_count> element = {
    water, // WATER FALL
    earth, // STONE
    earth, // EARTH WAVE
    earth, // METEOR
    wind,  // WIND CUTTER
    water, // ICE STORM
    water, // FREEZE
    fire,  // FIRE BALL
    fire,  // FIRE WALL
    fire,  // FIRE STORM
    fire,  // FLAME
    light, // LIGHTNING VOLT
    light, // FLASH
    dark,  // SEATH
    water, // DISPOISON
    fire,  // RESIST FIRE
    earth, // EARTH HEAL
    wind,  // MISSILE SHIELD
    light, // LIGHT
    wind,  // BREATH
};
} // namespace

std::optional<SpellCrystal> spell_crystal(u8 spell, const std::array<int, spell_count> &mp_costs) {
    if (spell >= spell_count)
        return std::nullopt;
    int level = 1;
    for (std::size_t other = 0; other < spell_count; ++other)
        if (element[other] == element[spell] &&
            (mp_costs[other] < mp_costs[spell] || (mp_costs[other] == mp_costs[spell] && other < spell)))
            ++level;
    return SpellCrystal{element[spell], level};
}
} // namespace kf
