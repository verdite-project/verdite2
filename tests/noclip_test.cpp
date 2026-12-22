// Unit tests for noclip flight's arithmetic (port/include/kf/platform/noclip.h).
#include <kf/platform/noclip.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace kf;

namespace {
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}
bool near(double a, double b, double by = 0.5) { return std::fabs(a - b) <= by; }

constexpr FlightPoint start{80000, -5000, 80000};
constexpr FlightInput still{};
constexpr FlightInput ahead{.forward = 1, .strafe = 0, .rise = 0, .fast = false};

FlightPoint one_second(const FlightInput &input, ViewAngles view, const FlightOptions &options = {}) {
    NoclipFlight flight;
    flight.begin(start);
    FlightPoint at{};
    for (int i = 0; i < 20; ++i)
        at = flight.step(input, view, options, 0.0, 0.05);
    return at;
}

void directions() {
    const FlightPoint north = one_second(ahead, {0, 0});
    expect(near(north.z, 87000) && near(north.x, 80000) && near(north.y, -5000), "yaw 0: 7000 a second along +z");
    const FlightPoint quarter = one_second(ahead, {0, 1024});
    expect(near(quarter.x, 73000) && near(quarter.z, 80000), "a quarter turn left: along -x");
    const FlightPoint down = one_second(ahead, {512, 0});
    expect(near(down.y, -5000 + 7000 * std::sqrt(0.5)) && near(down.z, 80000 + 7000 * std::sqrt(0.5)),
           "looking down 45 degrees: down (y grows) as much as ahead");
    const FlightPoint right = one_second({0, 1, 0, false}, {512, 0});
    expect(near(right.x, 87000) && near(right.y, -5000), "strafe right: +x at yaw 0, level");
    expect(near(one_second({0, 0, 1, false}, {0, 0}).y, -12000), "rise: y falls");
}

void options() {
    expect(near(one_second({0, 0, 1, true}, {0, 0}).y, -33000), "fast: four times");
    FlightOptions turned;
    turned.invert_rise = turned.invert_strafe = true;
    expect(near(one_second({0, 0, 0.5f, false}, {0, 0}, turned).y, -1500), "inverted rise sinks");
    expect(near(one_second({0, 1, 0, false}, {0, 0}, turned).x, 73000), "inverted strafe");
}

void same_speed_at_any_rate() {
    NoclipFlight slow, quick;
    slow.begin(start);
    quick.begin(start);
    FlightPoint a{}, b{};
    for (int i = 0; i < 10; ++i)
        a = slow.step(ahead, {0, 300}, {}, 0.0, 0.1);
    for (int i = 0; i < 100; ++i)
        b = quick.step(ahead, {0, 300}, {}, 0.0, 0.01);
    expect(near(a.x, b.x) && near(a.z, b.z), "10 steps a second or 100: the same place");
}

void glide() {
    NoclipFlight flight;
    flight.begin(start);
    const FlightPoint first = flight.step(ahead, {0, 0}, {}, 0.35, 0.05);
    expect(first.z > start.z && first.z < start.z + 175.0, "the glide builds up");
    const FlightPoint coasting = flight.step(still, {0, 0}, {}, 0.35, 0.05);
    expect(coasting.z > first.z, "and carries on after the stick is let go");
    flight.begin(start);
    expect(near(flight.step(still, {0, 0}, {}, 0.35, 0.05).z, start.z, 1e-9), "begin drops the glide");
}

void stays_in_the_map() {
    NoclipFlight flight;
    flight.begin({3000, 0, 3000});
    FlightPoint at{};
    for (int i = 0; i < 100; ++i)
        at = flight.step({1, 0, -1, true}, {0, 1536}, {}, 0.0, 0.1);
    expect(at.x == 2048 && at.z == 2048 && at.y == 10000, "held a tile inside the edges");
}

void trailing_view() {
    TrailingView view;
    ViewAngles shown = view.step({10, 4090 - 4096}, 0.25, 0.05);
    expect(shown.pitch == 10 && shown.yaw == -6, "the first step is the game's own view");
    // The game turns 20 a step from what is shown; the view follows, late.
    int turned = 0;
    for (int i = 0; i < 10; ++i) {
        shown = view.step({shown.pitch, shown.yaw + 20}, 0.25, 0.05);
        turned += 20;
    }
    expect(shown.yaw > 0 && shown.yaw < turned - 6, "behind the input while turning");
    for (int i = 0; i < 200; ++i)
        shown = view.step(shown, 0.25, 0.05);
    expect(std::abs(shown.yaw - (turned - 6)) <= 1, "and arrives, losing nothing");
}

void trailing_view_wraps() {
    TrailingView view;
    ViewAngles shown = view.step({0, 2040}, 0.25, 0.05);
    for (int i = 0; i < 5; ++i)
        shown = view.step({0, shown.yaw + 10 >= 2048 ? shown.yaw + 10 - 4096 : shown.yaw + 10}, 0.25, 0.05);
    for (int i = 0; i < 200; ++i)
        shown = view.step(shown, 0.25, 0.05);
    expect(std::abs(shown.yaw - (2090 - 4096)) <= 1, "over the half turn the short way");
}

void trailing_view_pitch_limit() {
    TrailingView view;
    ViewAngles shown = view.step({690, 0}, 0.25, 0.05);
    for (int i = 0; i < 100; ++i)
        shown = view.step({shown.pitch + 30, 0}, 0.25, 0.05);
    expect(shown.pitch <= 700, "never past the game's pitch limit");
}
} // namespace

int main() {
    directions();
    options();
    same_speed_at_any_rate();
    glide();
    stays_in_the_map();
    trailing_view();
    trailing_view_wraps();
    trailing_view_pitch_limit();
    if (failures == 0)
        std::printf("noclip: all passed\n");
    return failures == 0 ? 0 : 1;
}
