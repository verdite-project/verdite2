// Unit tests for the map key's press logic (port/include/kf/platform/map_key.h).
#include <kf/platform/map_key.h>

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
} // namespace

int main() {
    expect(map_press_meaning(false) == MapPress::open, "map down: a press opens it");
    expect(map_press_meaning(true) == MapPress::close, "map up: a press closes it");
    expect(map_close_buttons(1000, 1000) == map_close_button, "Circle at the press");
    expect(map_close_buttons(1000, 1000 + map_close_hold_ns - 1) == map_close_button, "held to the end");
    expect(map_close_buttons(1000, 1000 + map_close_hold_ns) == 0, "then released");
    if (failures == 0)
        std::printf("map key: all passed\n");
    return failures == 0 ? 0 : 1;
}
