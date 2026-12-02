// Unit tests for the crash report's state text (port/include/kf/platform/crash_report.h).
#include <kf/platform/crash_report.h>

#include <cstdio>
#include <cstring>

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
    char text[512];
    KfGamePlayer player{};
    crash_state_text(text, sizeof text, "PSX.EXE", player);
    expect(std::strcmp(text, "program: PSX.EXE\nno area loaded\n") == 0, "before an area");
    player = {1, 3, 100, -200, 300, 40, 50, 10, 30, 1024, -64};
    crash_state_text(text, sizeof text, "GAME.EXE", player);
    expect(std::strstr(text, "region: 3\n") && std::strstr(text, "position: 100 -200 300\n") &&
               std::strstr(text, "hp: 40/50\n") && std::strstr(text, "yaw: 1024 pitch: -64\n"),
           "an area's fields");
    char small[12];
    const std::size_t length = crash_state_text(small, sizeof small, "GAME.EXE", player);
    expect(length == sizeof small - 1 && small[length] == '\0', "cut to the buffer, terminated");
    if (failures == 0)
        std::printf("crash report: all passed\n");
    return failures == 0 ? 0 : 1;
}
