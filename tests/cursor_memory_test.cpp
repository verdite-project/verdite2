// Unit tests for cursor memory's placement (port/include/kf/platform/cursor_memory.h).
#include <kf/platform/cursor_memory.h>

#include <array>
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

bool is(ListCursor c, u8 selected, u8 scroll, u8 row) {
    return c.selected == selected && c.scroll == scroll && c.cursor_row == row;
}
} // namespace

int main() {
    const std::array<u8, 8> ids = {70, 71, 72, 75, 80, 81, 90, 91};
    expect(is(cursor_place(ids, 5, std::nullopt), 0, 0, 0), "nothing remembered: the first entry");
    expect(is(cursor_place(ids, 5, Remembered{72, 2}), 2, 0, 2), "the same id, within the window");
    expect(is(cursor_place(ids, 5, Remembered{90, 6}), 6, 2, 4), "past the window: scrolled, cursor at the bottom");
    expect(is(cursor_place(ids, 5, Remembered{73, 3}), 3, 0, 3), "id gone: the same row, the next entry");
    expect(is(cursor_place(ids, 5, Remembered{99, 12}), 7, 3, 4), "row past the end: the last entry");
    expect(is(cursor_place({}, 5, Remembered{72, 2}), 0, 0, 0), "an empty list");
    if (failures == 0)
        std::printf("cursor memory: all passed\n");
    return failures == 0 ? 0 : 1;
}
