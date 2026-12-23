#ifndef KF_PLATFORM_GYRO_H
#define KF_PLATFORM_GYRO_H

// A pad's gyroscope as turns in the game's angle units (4096 a turn): its
// rates, sampled as the pad reports them, are integrated until someone takes
// them. A rate under the rest threshold is a hand holding still, not a turn.
// Motion nobody took for stale_ns is dropped, so a turn made in play does not
// arrive all at once when a turning screen opens. Host thread for add,
// any one thread for take.

#include <kf/platform/types.h>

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
// Gyro aim: while a bow is drawn, the pad's turn steers the view one to one,
// on top of the stick or the mouse (Verdite2's GyroAim). The player update asks
// per axis; this splits one update's turn into whole units of turn (Left
// positive, as the game's buttons push it) and pitch (down positive), carrying
// the fractions. Game thread.
class GyroAim {
public:
    // Once an update: the gyro's turn since the last, whether a bow is drawn
    // (otherwise the turn is spent on nothing), and the look's pitch inversion.
    void begin_update(GyroTurn turn, bool bow_drawn, bool invert_pitch);
    s32 turn_share() const { return turn_; }
    s32 pitch_share() const { return pitch_; }

private:
    float turn_carry_ = 0.0f, pitch_carry_ = 0.0f;
    s32 turn_ = 0, pitch_ = 0;
};
} // namespace kf

#endif // KF_PLATFORM_GYRO_H
