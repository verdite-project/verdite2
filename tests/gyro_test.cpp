// Unit tests for the gyroscope's turns (port/include/kf/platform/gyro.h).
#include <kf/platform/gyro.h>

#include <cmath>
#include <cstdio>

using namespace kf;

namespace {
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

constexpr std::uint64_t ms = 1'000'000;
constexpr float pi = 3.14159265f;

void a_quarter_turn() {
    GyroAccumulator gyro;
    gyro.take(1000 * ms);
    for (int i = 0; i < 10; ++i)
        gyro.add(0.0f, pi / 2.0f, 0.1f); // pi/2 rad/s for a second
    const GyroTurn turn = gyro.take(1050 * ms);
    expect(std::fabs(turn.yaw - 1024.0f) < 1.0f, "a quarter turn is 1024 units");
    expect(turn.pitch == 0.0f, "no pitch");
    expect(gyro.take(1060 * ms).yaw == 0.0f, "taken: nothing left");
}

void rest_is_still() {
    GyroAccumulator gyro;
    gyro.take(0);
    gyro.add(0.04f, -0.049f, 0.1f);
    const GyroTurn turn = gyro.take(10 * ms);
    expect(turn.yaw == 0.0f && turn.pitch == 0.0f, "under 0.05 rad/s: a still hand");
}

void stale_motion_is_dropped() {
    GyroAccumulator gyro;
    gyro.take(0);
    gyro.add(1.0f, 1.0f, 0.1f);
    expect(gyro.take(500 * ms).yaw == 0.0f, "taken late: dropped");
    gyro.add(1.0f, 0.0f, 0.1f);
    expect(gyro.take(550 * ms).pitch > 0.0f, "then taken in time: kept");
}

void bad_samples() {
    GyroAccumulator gyro;
    gyro.take(0);
    gyro.add(NAN, 1.0f, 0.1f);
    gyro.add(1.0f, 1.0f, -1.0f);
    gyro.add(0.0f, 1.0f, 5.0f); // a gap: a tenth of a second at most
    const GyroTurn turn = gyro.take(10 * ms);
    expect(std::fabs(turn.yaw - 0.1f * 4096.0f / (2.0f * pi)) < 0.5f, "only the long sample, clamped");
}
} // namespace

int main() {
    a_quarter_turn();
    rest_is_still();
    stale_motion_is_dropped();
    bad_samples();
    if (failures == 0)
        std::printf("gyro: all passed\n");
    return failures == 0 ? 0 : 1;
}
