#ifndef KF_PLATFORM_GYRO_H
#define KF_PLATFORM_GYRO_H

// A pad's gyroscope as turns in the game's angle units (4096 a turn): its
// rates, sampled as the pad reports them, are integrated until someone takes
// them. A rate under the rest threshold is a hand holding still, not a turn.
// Motion nobody took for stale_ns is dropped, so a turn made in play does not
// arrive all at once when a turning screen opens. Host thread for add,
// any one thread for take.

#include <cstdint>

namespace kf {
struct GyroTurn {
    float yaw = 0.0f;   // the pad turned left (counter-clockwise from above) positive
    float pitch = 0.0f; // the pad tipped back (its far edge up) positive
};

class GyroAccumulator {
public:
    static constexpr float rest_radians_per_second = 0.05f;
    static constexpr std::uint64_t stale_ns = 200'000'000;
    static constexpr float longest_sample_seconds = 0.1f;

    // One sample: rates in radians a second about the pad's x (pitch) and y
    // (yaw), as SDL reports a gyroscope, held for seconds.
    void add(float pitch_rate, float yaw_rate, float seconds);
    // The turn since the last take, at now_ns; dropped if that was long ago.
    GyroTurn take(std::uint64_t now_ns);

private:
    GyroTurn pending_;
    std::uint64_t last_take_ns_ = 0;
};
} // namespace kf

#endif // KF_PLATFORM_GYRO_H
