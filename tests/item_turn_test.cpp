// Unit tests for turning the item preview (port/include/kf/platform/item_turn.h).
#include <kf/platform/item_turn.h>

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
    PreviewTurner turner(ItemTurnOptions{true, 100.0f});
    const PreviewTurn still = turner.update({0, 0, 0.1f, -0.1f}, 0.15f);
    expect(!still.holding && still.tilt == 0, "inside the deadzone: the game's spin");
    const PreviewTurn right = turner.update({0, 0, 1.0f, 0}, 0.15f);
    expect(right.holding && right.yaw_step == -100 && right.tilt == 0, "full right: a full step, no tip");
    for (int i = 0; i < 20; ++i)
        turner.update({0, 0, 0, 1.0f}, 0.15f);
    expect(turner.update({0, 0, 0, 1.0f}, 0.15f).tilt == -1024, "down: tips to a quarter turn and no further");
    PreviewTurn eased{};
    for (int i = 0; i < 80; ++i)
        eased = turner.update({0, 0, 0, 0}, 0.15f);
    expect(!eased.holding && eased.tilt > -16 && eased.tilt <= 0, "let go: the tip eases back");
    PreviewTurner held(ItemTurnOptions{true, 100.0f});
    const PreviewTurn turned = held.update({0, 0, 0, 0}, 0.15f, GyroTurn{30.0f, -20.0f});
    expect(turned.holding && turned.yaw_step == -30 && turned.tilt == 20, "the gyro alone turns it, as the pad turns");
    const PreviewTurn both = held.update({0, 0, 1.0f, 0}, 0.15f, GyroTurn{10.0f, 0.0f});
    expect(both.yaw_step == -110, "the gyro adds to the stick");
    PreviewTurner off(ItemTurnOptions{false, 100.0f});
    expect(!off.update({0, 0, 1.0f, 1.0f}, 0.15f).holding, "off: never holding");
    if (failures == 0)
        std::printf("item turn: all passed\n");
    return failures == 0 ? 0 : 1;
}
