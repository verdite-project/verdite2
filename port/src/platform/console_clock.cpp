#include <kf/platform/console_clock.h>
#include <kf/platform/host.h>

namespace kf {
namespace {
constexpr std::uint64_t ns_per_second = 1'000'000'000, ticks_per_second = 60;
std::uint64_t ahead_ns; // of the host clock, modulo 2^64: a load can put it behind
} // namespace

std::uint64_t console_clock_ns() { return host_clock_ns() + ahead_ns; }

std::uint64_t console_clock_tick() {
    const std::uint64_t now = console_clock_ns();
    return now / ns_per_second * ticks_per_second + now % ns_per_second * ticks_per_second / ns_per_second;
}

void console_wait_until_ns(std::uint64_t target_ns) {
    const std::uint64_t now = console_clock_ns();
    host_wait_until_ns(host_clock_ns() + (target_ns > now ? target_ns - now : 0));
}

void console_wait_until_tick(std::uint64_t tick) {
    console_wait_until_ns(tick / ticks_per_second * ns_per_second +
                          (tick % ticks_per_second * ns_per_second + ticks_per_second - 1) / ticks_per_second);
}

void console_clock_set(std::uint64_t now_ns) { ahead_ns = now_ns - host_clock_ns(); }
} // namespace kf
