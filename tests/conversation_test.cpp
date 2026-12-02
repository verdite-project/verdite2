// Unit tests for conversations' button reading (port/include/kf/platform/conversation.h).
#include <kf/platform/conversation.h>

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
    constexpr u32 interact = 0x40, cancel = 0x20;
    expect(line_close_from(0x40, interact, cancel) == LineClose::interact, "Interact");
    expect(line_close_from(0x20, interact, cancel) == LineClose::cancel, "Cancel");
    expect(line_close_from(0x60, interact, cancel) == LineClose::cancel, "both: Cancel wins");
    expect(line_close_from(0x1000, interact, cancel) == LineClose::other, "another button");
    expect(line_close_from(0, interact, cancel) == LineClose::other, "released already");
    if (failures == 0)
        std::printf("conversation: all passed\n");
    return failures == 0 ? 0 : 1;
}
