// Unit tests for dragging the item preview (port/include/kf/platform/preview_drag.h).
#include <kf/platform/preview_drag.h>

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
constexpr MenuRect box{100, 60, 40, 20}; // its middle at 120, 70

void a_press_on_the_model_holds_it() {
    PreviewDrag drag;
    expect(!drag.press({120, 70}, 0), "no preview: the menu's press");
    drag.drawn(box, 0);
    expect(!drag.press({150, 70}, 10 * ms), "beside it: the menu's");
    expect(drag.press({120, 88}, 10 * ms), "in the square round it");
    drag.move({130, 83});
    drag.move({-40, 83}); // out of the picture and back
    drag.move({130, 83});
    const MouseTurn turn = drag.take_turn();
    expect(turn.right == 160 && turn.down == -80, "16 units a pixel, right and down");
    expect(drag.take_turn().right == 0, "taken once");
    drag.move({131, 83});
    drag.release();
    drag.move({200, 83});
    expect(!drag.held() && drag.take_turn().right == 16, "let go: only the motion until then");
}

void a_model_seen_edge_on_keeps_its_square() {
    PreviewDrag drag;
    drag.drawn(box, 0);
    drag.drawn({118, 60, 4, 20}, 20 * ms);
    expect(drag.press({138, 70}, 30 * ms), "as wide as it has been");
}

void a_preview_put_away_is_not_there() {
    PreviewDrag drag;
    drag.drawn(box, 0);
    expect(!drag.press({120, 70}, 300 * ms), "no longer drawn");
    drag.drawn(box, 400 * ms);
    expect(drag.press({120, 70}, 410 * ms), "back again");
    drag.move({125, 70});
    drag.forget();
    expect(!drag.held() && drag.take_turn().right == 0, "another item: let go");
    expect(!drag.press({120, 70}, 420 * ms), "until it is drawn");
}
} // namespace

int main() {
    a_press_on_the_model_holds_it();
    a_model_seen_edge_on_keeps_its_square();
    a_preview_put_away_is_not_there();
    if (failures == 0)
        std::printf("preview drag: all passed\n");
    return failures == 0 ? 0 : 1;
}
