#ifndef KF_PLATFORM_RUMBLE_WAVE_H
#define KF_PLATFORM_RUMBLE_WAVE_H

// What a gamepad's actuators are asked to play, and how the pads that take more
// than two motor strengths are told. No SDL here, so it tests on its own.

#include <kf/platform/types.h>

#include <array>
#include <optional>
#include <span>

namespace kf {
// Two bands at once. A pad with two motors plays the strengths alone, the low
// band on its large one.
struct RumbleWave {
    float low_hz = 160, low = 0; // strengths, 0 to 1
    float high_hz = 320, high = 0;
    bool operator==(const RumbleWave &) const = default;
};

// A Switch Pro Controller's or Joy-Con's output report 0x10, both actuators
// alike; without a wave the one that stills them. count goes up by one a report.
using SwitchRumbleReport = std::array<u8, 10>;
[[nodiscard]] SwitchRumbleReport switch_rumble_report(const std::optional<RumbleWave> &wave, u8 count);

// The wave as sound, for the DualSense: over USB it is a sound card with four
// channels, the last two its actuators.
class HapticSound {
public:
    static constexpr int sample_rate = 48000, channels = 4;
    // Reached over the next block, so a change does not click.
    void set(const std::optional<RumbleWave> &wave);
    // The next samples, -1 to 1, whole frames of four channels.
    void fill(std::span<float> samples);

private:
    RumbleWave wanted_;
    float low_ = 0, high_ = 0; // the strengths at the end of the last block
    double low_phase_ = 0, high_phase_ = 0;
};
} // namespace kf

#endif // KF_PLATFORM_RUMBLE_WAVE_H
