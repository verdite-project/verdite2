#ifndef KF_PLATFORM_BOW_RUMBLE_H
#define KF_PLATFORM_BOW_RUMBLE_H

// Rumble with the bow (Verdite2's Rumble): a click as the arrow is nocked, a
// low creak in grains that rises in pitch and strength with the draw, a strain
// with a slow tremble at full draw, and a twang on the loose, as strong as the
// draw was, dying in a fifth of a second. The bow is read once a world update;
// the wave is worked out for the moment it is asked for. Game thread.

#include <kf/platform/rumble_wave.h>

#include <cstdint>
#include <optional>

namespace kf {
struct BowRumbleOptions {
    bool enabled = true;  // controls.rumble
    bool detailed = true; // controls.rumble_hd: by the pad's finer actuators, where it has them
};

// The bow as GAME holds it (port/game/bridge.cpp's kf_game_bow).
struct BowState {
    bool held = false;   // the Bow or the Arbalest is equipped
    bool loosed = false; // weapon_attack_mode 1: the arrow is away
    s32 clock = -1;      // weapon_attack_phase: -1 idle, the draw to 0x0FFF, then the loose
};

void bow_rumble_set_options(const BowRumbleOptions &options);
// Once a world update, between updates: reads the bow.
void bow_rumble_between_updates();
// The wave to play now; nothing for a still pad.
[[nodiscard]] std::optional<RumbleWave> bow_rumble_wave();

class BowRumble {
public:
    static constexpr s32 full_draw = 0x0FFF;
    static constexpr std::uint64_t nock_ns = 45'000'000;
    static constexpr std::uint64_t twang_ns = 200'000'000;
    // Without an update for this long the world has stopped, and a held draw's rumble with it.
    static constexpr std::uint64_t still_ns = 150'000'000;

    explicit BowRumble(BowRumbleOptions options = {}) : options_(options) {}
    // One world update's bow.
    void update(BowState bow, std::uint64_t now_ns);
    [[nodiscard]] std::optional<RumbleWave> wave(std::uint64_t now_ns);

private:
    [[nodiscard]] RumbleWave creak(std::uint64_t now_ns);

    BowRumbleOptions options_;
    BowState bow_;
    std::uint64_t updated_ns_ = 0, nocked_ns_ = 0, loosed_ns_ = 0;
    float tension_ = 0;     // the draw's, 0 to 1
    float twang_power_ = 0; // 0: none dying away
    std::uint64_t grain_ns_ = 0;
    float grain_level_ = 1;
    u32 grain_seed_ = 0x271D0;
};
} // namespace kf

#endif // KF_PLATFORM_BOW_RUMBLE_H
