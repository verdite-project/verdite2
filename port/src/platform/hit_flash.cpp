#include <kf/platform/hit_flash.h>

namespace kf {
s32 HitFlash::see(std::size_t slot, CreatureSighting creature, std::uint64_t now_ms) {
    constexpr std::uint64_t flash_ms = 300;
    if (slot >= slots_.size())
        slots_.resize(slot + 1);
    Slot &seen = slots_[slot];
    if (!creature.live) {
        seen = {};
        return 0;
    }
    if (seen.last.live && creature.health < seen.last.health) {
        seen.struck = true;
        seen.struck_ms = now_ms;
    }
    seen.last = creature;
    const std::uint64_t since_ms = now_ms - seen.struck_ms;
    if (!seen.struck || since_ms >= flash_ms)
        return 0;
    return static_cast<s32>(all_red_q12 * (flash_ms - since_ms) / flash_ms);
}
} // namespace kf
