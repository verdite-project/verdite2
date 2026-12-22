#ifndef KF_PLATFORM_HIT_FLASH_H
#define KF_PLATFORM_HIT_FLASH_H

// A creature flashes red when it is hurt (gameplay.hit_flash, off): Verdite1's
// flash, as main has it. The hit is read off the creature's HP, so a blow, a
// spell and a trap all flash; a heal, or a creature coming alive, does not. The
// flash is the game's own light colours blended toward King's Field's damage
// red, all of it at the blow and none 300 ms on. Game thread.

#include <kf/platform/types.h>

#include <cstddef>
#include <vector>

namespace kf {
struct HitFlashOptions {
    bool enabled = false; // gameplay.hit_flash
};
void hit_flash_set_options(const HitFlashOptions &options);
// The creatures are another game's now: none was hurt since the last frame.
void hit_flash_forget();

struct CreatureSighting {
    bool live; // awake: moving, fighting or dying, so drawn if in view
    u16 health;
};

class HitFlash {
public:
    static constexpr s32 all_red_q12 = 4096;
    // The creature in this slot as a frame finds it: how far its light goes to
    // red in that frame, 0 to all_red_q12.
    s32 see(std::size_t slot, CreatureSighting creature, std::uint64_t now_ms);
    // The slots hold other creatures now: an area was loaded.
    void forget() { slots_.clear(); }

private:
    struct Slot {
        CreatureSighting last{};
        bool struck = false;
        std::uint64_t struck_ms = 0;
    };
    std::vector<Slot> slots_;
};
}

#endif // KF_PLATFORM_HIT_FLASH_H
