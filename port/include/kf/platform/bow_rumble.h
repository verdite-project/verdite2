#ifndef KF_PLATFORM_BOW_RUMBLE_H
#define KF_PLATFORM_BOW_RUMBLE_H

// Rumble with the bow (Verdite2's Rumble, its Bow): a click as the arrow is
// nocked, a creak that rises with the draw's tension, a strain with a slow
// tremble at full draw, and a twang on the loose as strong as the draw was,
// dying in a fifth of a second. The bow's state is read once a world update;
// the motors are set from it. Game thread.

#include <kf/platform/types.h>

#include <cstdint>

namespace kf {
struct BowRumbleOptions {
    bool enabled = true; // controls.rumble
};

// The bow as GAME holds it (port/game/bridge.cpp's kf_game_bow).
struct BowState {
    bool held = false;   // the Bow or the Arbalest is equipped
    bool loosed = false; // weapon_attack_mode 1: the arrow is away
    s32 clock = -1;      // weapon_attack_phase: -1 idle, the draw to 0x0FFF, then the loose
};

struct Rumble {
    u16 low = 0, high = 0; // the two motors' strengths, 0..0xFFFF
};

void bow_rumble_set_options(const BowRumbleOptions &options);
// Once a world update, between updates: reads the bow, sets the pad's motors.
void bow_rumble_between_updates();

class BowRumble {
public:
    static constexpr s32 full_draw = 0x0FFF;
    static constexpr std::uint64_t click_ns = 60'000'000;
    static constexpr std::uint64_t twang_ns = 200'000'000;

    explicit BowRumble(BowRumbleOptions options = {}) : options_(options) {}
    // One world update's bow at now_ns: the motors to set.
    Rumble update(BowState bow, std::uint64_t now_ns);

private:
    BowRumbleOptions options_;
    BowState last_;
    std::uint64_t click_until_ns_ = 0;
    std::uint64_t twang_start_ns_ = 0;
    float twang_strength_ = 0.0f;
    s32 drawn_clock_ = 0; // the draw's furthest clock, for the twang
};
} // namespace kf

#endif // KF_PLATFORM_BOW_RUMBLE_H
