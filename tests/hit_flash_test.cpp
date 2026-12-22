// Unit tests for the hit flash's rule (port/include/kf/platform/hit_flash.h).
#include <kf/platform/hit_flash.h>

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

void a_blow_fades_over_300_ms() {
    HitFlash flash;
    expect(flash.see(3, {true, 50}, 1000) == 0, "first seen: no flash");
    expect(flash.see(3, {true, 40}, 1010) == HitFlash::all_red_q12, "all red at the blow");
    expect(flash.see(3, {true, 40}, 1160) == HitFlash::all_red_q12 / 2, "half way at 150 ms");
    expect(flash.see(3, {true, 40}, 1310) == 0, "gone at 300 ms");
    expect(flash.see(3, {true, 40}, 9000) == 0, "and stays gone");
    expect(flash.see(3, {true, 30}, 9001) == HitFlash::all_red_q12, "a second blow flashes again");
    expect(flash.see(4, {true, 30}, 9001) == 0, "another creature does not");
}

void only_a_hit_flashes() {
    HitFlash flash;
    flash.see(0, {true, 50}, 0);
    expect(flash.see(0, {true, 60}, 10) == 0, "a heal");
    expect(flash.see(0, {false, 60}, 20) == 0, "asleep");
    expect(flash.see(0, {true, 20}, 30) == 0, "awake again with less");
    flash.see(1, {true, 50}, 0);
    flash.forget();
    expect(flash.see(1, {true, 5}, 10) == 0, "another area's creature in the slot");
}
} // namespace

int main() {
    a_blow_fades_over_300_ms();
    only_a_hit_flashes();
    if (failures == 0)
        std::printf("hit flash: all passed\n");
    return failures == 0 ? 0 : 1;
}
