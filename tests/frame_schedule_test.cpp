#include <kf/platform/frame_schedule.h>

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

using namespace kf;

namespace {
constexpr std::uint64_t ms = 1'000'000;
constexpr std::uint64_t period = 7 * ms;

// The next frame is due at 107 ms.
FrameSchedule shown_at_100_ms() {
    FrameSchedule schedule;
    schedule.frame_shown(100 * ms, period);
    return schedule;
}
} // namespace

TEST_CASE("frame schedule: a late frame does not push the rest back") {
    FrameSchedule schedule = shown_at_100_ms();
    CHECK(schedule.due_ns() == 107 * ms);
    schedule.frame_shown(109 * ms, period);
    CHECK(schedule.due_ns() == 114 * ms);
}

TEST_CASE("frame schedule: more than a period late, it starts again from now") {
    FrameSchedule schedule = shown_at_100_ms();
    schedule.frame_shown(150 * ms, period);
    CHECK(schedule.due_ns() == 157 * ms);
}

TEST_CASE("frame schedule: frames shown while the clock is stopped do not put the next one off") {
    FrameSchedule schedule = shown_at_100_ms();
    for (int i = 0; i < 1000; ++i)
        schedule.frame_shown(103 * ms, period);
    CHECK(schedule.due_ns() == 107 * ms);
}

TEST_CASE("frame schedule: stopped just as a frame is due, the next is one period on") {
    FrameSchedule schedule = shown_at_100_ms();
    for (int i = 0; i < 1000; ++i)
        schedule.frame_shown(107 * ms, period);
    CHECK(schedule.due_ns() == 114 * ms);
}

TEST_CASE("frame schedule: a shorter period counts at once") {
    FrameSchedule schedule;
    schedule.frame_shown(100 * ms, 50 * ms);
    schedule.frame_shown(101 * ms, period);
    CHECK(schedule.due_ns() == 108 * ms);
}

TEST_CASE("frame schedule: with no frame limit the next is due at once") {
    FrameSchedule schedule = shown_at_100_ms();
    schedule.frame_shown(103 * ms, 0);
    CHECK(schedule.due_ns() == 103 * ms);
    schedule.frame_shown(103 * ms, 0);
    CHECK(schedule.due_ns() == 103 * ms);
}
