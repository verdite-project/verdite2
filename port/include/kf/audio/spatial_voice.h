#ifndef KF_AUDIO_SPATIAL_VOICE_H
#define KF_AUDIO_SPATIAL_VOICE_H

// One voice heard from a direction instead of through its two volumes: a
// low-pass for behind, then for each ear a delay, the head's shadow and a level.

#include <kf/audio/frame.h>

#include <array>
#include <cstddef>

namespace kf {
struct EarTarget {
    float level = 0;        // in the game's volume units, 0 to 127
    float delay_frames = 0; // how much later the sound reaches this ear, up to 29
    float shelf = 1;        // the head's gain at the top of the band; 1 is none
};
struct SpatialTarget {
    EarTarget left, right;
    float rear = 0; // how much of the behind low-pass is mixed in, 0 to 1
};

class SpatialVoice {
public:
    explicit SpatialVoice(const SpatialTarget &target) : target_(target), now_(target) {}
    // Where the voice is from now on, reached over about 15 ms.
    void aim(const SpatialTarget &target) { target_ = target; }
    // The voice's next sample as each ear hears it, times the ear's level.
    StereoFrame process(float sample);

private:
    static constexpr std::size_t ring_length = 64;
    struct Shelf {
        float input = 0;
        float output = 0;
    };
    void approach_target();
    [[nodiscard]] float delayed(float delay_frames) const;
    static float shadowed(Shelf &state, float sample, float gain);

    SpatialTarget target_, now_;
    std::array<float, ring_length> ring_{};
    std::size_t position_ = 0;
    float low_passed_ = 0;
    Shelf left_, right_;
};
}

#endif // KF_AUDIO_SPATIAL_VOICE_H
