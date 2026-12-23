#include <kf/platform/rumble_wave.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace kf {
namespace {
// The Switch's codes are as dekuNukem's Nintendo_Switch_Reverse_Engineering has
// them (rumble_data_table.md).
struct Band {
    float lowest_hz, highest_hz;
};
constexpr Band low_band{40.875f, 626}, high_band{81.75f, 1252};

int frequency_code(float hz, Band band) {
    return static_cast<int>(std::lround(std::log2(std::clamp(hz, band.lowest_hz, band.highest_hz) / 10) * 32));
}

// 0 to 100: a line for the faintest, then two logarithmic pieces.
int strength_code(float strength) {
    if (!(strength > 0))
        return 0;
    const float s = std::min(strength, 1.0f);
    const float code = s > 0.23f ? std::log2(s * 8.7f) * 32 : s > 0.12f ? std::log2(s * 17) * 16 : s / 0.12f * 16;
    return std::clamp(static_cast<int>(std::lround(code)), 0, 100);
}

std::array<u8, 4> actuator_bytes(const RumbleWave &wave) {
    const int high_hz = (frequency_code(wave.high_hz, high_band) - 0x60) * 4;
    const int low_hz = frequency_code(wave.low_hz, low_band) - 0x40;
    const int high = strength_code(wave.high), low = strength_code(wave.low);
    return {static_cast<u8>(high_hz & 0xFF), static_cast<u8>(high * 2 | (high_hz >> 8 & 1)),
            static_cast<u8>(low_hz | (low % 2 != 0 ? 0x80 : 0)), static_cast<u8>(0x40 + low / 2)};
}

double phase_step(float hz) { return 2 * std::numbers::pi * std::clamp(hz, 20.0f, 1000.0f) / HapticSound::sample_rate; }
} // namespace

SwitchRumbleReport switch_rumble_report(const std::optional<RumbleWave> &wave, u8 count) {
    const std::array<u8, 4> actuator = actuator_bytes(wave.value_or(RumbleWave{}));
    SwitchRumbleReport report{0x10, static_cast<u8>(count & 0x0F)};
    std::ranges::copy(actuator, report.begin() + 2);
    std::ranges::copy(actuator, report.begin() + 6);
    return report;
}

void HapticSound::set(const std::optional<RumbleWave> &wave) {
    if (wave)
        wanted_ = *wave;
    else
        wanted_.low = wanted_.high = 0; // the pitch stays while it fades
}

void HapticSound::fill(std::span<float> samples) {
    const std::size_t frames = samples.size() / channels;
    const float low_from = low_, high_from = high_;
    low_ = std::clamp(wanted_.low, 0.0f, 1.0f);
    high_ = std::clamp(wanted_.high, 0.0f, 1.0f);
    const double low_step = phase_step(wanted_.low_hz), high_step = phase_step(wanted_.high_hz);
    std::ranges::fill(samples, 0.0f);
    for (std::size_t frame = 0; frame < frames; ++frame) {
        const float along = static_cast<float>(frame + 1) / static_cast<float>(frames);
        const float sample = 0.5f * (std::lerp(low_from, low_, along) * static_cast<float>(std::sin(low_phase_)) +
                                     std::lerp(high_from, high_, along) * static_cast<float>(std::sin(high_phase_)));
        samples[frame * channels + 2] = samples[frame * channels + 3] = sample;
        low_phase_ += low_step;
        high_phase_ += high_step;
    }
    low_phase_ = std::fmod(low_phase_, 2 * std::numbers::pi);
    high_phase_ = std::fmod(high_phase_, 2 * std::numbers::pi);
}
} // namespace kf
