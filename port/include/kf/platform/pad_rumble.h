#ifndef KF_PLATFORM_PAD_RUMBLE_H
#define KF_PLATFORM_PAD_RUMBLE_H

// Plays rumble waves on a gamepad by the best way it has: a Switch pad's HD
// rumble, a DualSense's actuators over USB, else its two motors. Game thread.

#include <kf/platform/rumble_wave.h>

#include <SDL3/SDL_gamepad.h>

#include <cstdint>
#include <memory>

namespace kf {
enum class RumbleDetail : u8 { motors, full }; // full: the finer ways where the pad has one

// One way of playing them.
class RumbleOutput {
public:
    virtual ~RumbleOutput() = default;
    // False when the pad no longer takes it.
    [[nodiscard]] virtual bool play(const RumbleWave &wave) = 0;
    virtual void stop() = 0;
};

class PadRumble {
public:
    // The pad to play on, borrowed until another or null is given: give null
    // before it is closed. A detail other than the last looks for its way again.
    void use(SDL_Gamepad *pad, RumbleDetail detail);
    // Called often: a wave is sent when it changes and again before it runs out.
    void play(const std::optional<RumbleWave> &wave, std::uint64_t now_ms);

private:
    SDL_Gamepad *pad_ = nullptr;
    RumbleDetail detail_ = RumbleDetail::motors;
    std::unique_ptr<RumbleOutput> output_; // null: none of the finer ways yet, and no wave
    std::optional<RumbleWave> sent_;
    std::uint64_t sent_ms_ = 0;
};
} // namespace kf

#endif // KF_PLATFORM_PAD_RUMBLE_H
