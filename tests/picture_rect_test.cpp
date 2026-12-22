// Unit tests for the picture's place in the window (port/include/kf/renderer/picture_rect.h).
#include <kf/renderer/picture_rect.h>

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

bool is(PictureRect rect, int x, int y, int width, int height) {
    return rect.x == x && rect.y == y && rect.width == width && rect.height == height;
}
bool near(PicturePoint point, float x, float y) {
    return std::fabs(point.x - x) < 0.01f && std::fabs(point.y - y) < 0.01f;
}

constexpr PictureShape original = {320, 240, 0}, wide = {320, 240, 53};

void the_place() {
    expect(is(picture_rect(original, 960, 720), 0, 0, 960, 720), "4:3 fills a 4:3 window");
    expect(is(picture_rect(original, 1920, 1080), 240, 0, 1440, 1080), "bars at the sides");
    expect(is(picture_rect(original, 960, 1000), 0, 140, 960, 720), "bars above and below");
    expect(is(picture_rect({640, 480, 0}, 960, 720), 0, 0, 960, 720), "4:3 whatever the display's width");
    expect(picture_rect(wide, 1920, 1080).width == 1917, "16:9 nearly fills a 16:9 window");
    expect(picture_rect(original, 0, 720).width == 0, "no window");
    expect(picture_rect({0, 0, 0}, 960, 720).width == 0, "no display");
}

void points() {
    const PictureRect place = picture_rect(original, 1920, 1080);
    const auto middle = picture_from_window(original, place, {960, 540});
    expect(middle && near(*middle, 160, 120), "the middle");
    expect(!picture_from_window(original, place, {239, 540}), "the bar is not the picture");
    expect(!picture_from_window(original, place, {std::nanf(""), 540}), "nor is no number");
    expect(!picture_from_window(original, {}, {0, 0}), "nor anything without a picture");

    const PictureRect wide_place = picture_rect(wide, 1917, 1080);
    const auto left = picture_from_window(wide, wide_place, {0, 0});
    expect(left && near(*left, -53, 0), "the left margin is negative columns");
    const auto back = picture_from_window(wide, wide_place, window_from_picture(wide, wide_place, {31, 201}));
    expect(back && near(*back, 31, 201), "there and back");
}
} // namespace

int main() {
    the_place();
    points();
    if (failures == 0)
        std::printf("picture rect: all passed\n");
    return failures == 0 ? 0 : 1;
}
