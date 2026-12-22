#ifndef KF_AUDIO_CD_INPUT_H
#define KF_AUDIO_CD_INPUT_H

// The sound processor's CD input: the movies' sound, queued as the disc's
// sectors are read and played at the mixer's rate.

#include <kf/audio/frame.h>
#include <kf/audio/interpolation.h>

#include <array>
#include <span>
#include <vector>

namespace kf {
class CdInput {
public:
    CdInput();

    // 16-bit samples, interleaved when channels is 2, after what is already
    // queued; with the queue full the oldest are dropped.
    void queue(std::span<const s16> samples, unsigned channels, unsigned rate_hz);
    // Silence at once, as stopping the drive makes it.
    void clear();
    // The next frame at the mixer's rate. The console's own choice, gaussian,
    // draws a line between the samples here, as main does.
    StereoFrame next(Interpolation interpolation);
    // Whether sound is coming out: enough was queued to start, and it has not run dry.
    [[nodiscard]] bool playing() const { return playing_; }

private:
    struct Sample {
        s16 left = 0;
        s16 right = 0;
    };
    void advance();

    std::vector<Sample> ring_;
    std::size_t first_ = 0;
    std::size_t queued_ = 0;
    std::array<s16, interpolation_taps> left_{};
    std::array<s16, interpolation_taps> right_{};
    unsigned rate_hz_ = 37800;
    double position_ = 0; // past the window's middle, in source samples
    unsigned held_ = 0;   // samples made up since the queue ran dry
    bool playing_ = false;
};
}

#endif // KF_AUDIO_CD_INPUT_H
