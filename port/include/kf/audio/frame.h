#ifndef KF_AUDIO_FRAME_H
#define KF_AUDIO_FRAME_H

namespace kf {
// The rate the console's sound processor and the port's mixer run at.
inline constexpr unsigned mixer_rate_hz = 44100;

// One stereo sample, 1.0 being full scale.
struct StereoFrame {
    float left = 0;
    float right = 0;
};
}

#endif // KF_AUDIO_FRAME_H
