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

TurnInputs stick(float x, float y) {
    TurnInputs inputs;
    inputs.sticks = {0, 0, x, y};
    return inputs;
}

void a_grip_holds_it_still() {
    ItemTurner turner;
    TurnInputs inputs;
    inputs.gripped = true;
    const ItemTurn held = turner.update(inputs, 0);
    expect(held.holding && held.right_step == 0 && held.tilt == 0, "held by the mouse: no spin, no turn");
}

void the_stick_turns_and_tips() {
    ItemTurner turner(ItemTurnOptions{true, 2000.0f});
    expect(!turner.update(stick(0.1f, -0.1f), 0).holding, "inside the deadzone: the game's spin");
    const ItemTurn right = turner.update(stick(1, 0), 50);
    expect(right.holding && right.right_step == 100 && right.tilt == 0, "full right for 50 ms: 100 units right, no tip");
    ItemTurn down{};
    for (std::uint64_t ms = 100; ms <= 1100; ms += 50)
        down = turner.update(stick(0, 1), ms);
    expect(down.tilt == 1024, "down brings the near side down, a quarter turn and no further");
    TurnInputs inverted = stick(1, 1);
    inverted.look.invert_turn = inverted.look.invert_pitch = true;
    ItemTurner other(ItemTurnOptions{true, 2000.0f});
    other.update(inverted, 0);
    const ItemTurn against = other.update(inverted, 50);
    expect(against.right_step < 0 && against.tilt < 0, "inverted as the look is");
}

void let_go_it_waits_then_spins() {
    ItemTurner turner;
    turner.update(stick(0, 0), 0);
    const s32 tilt = turner.update(stick(0, 1), 50).tilt;
    ItemTurn left{};
    for (std::uint64_t ms = 100; ms <= 1500; ms += 50)
        left = turner.update(stick(0, 0), ms);
    expect(left.holding && left.right_step == 0 && left.tilt == tilt, "held still where it was left");
    for (std::uint64_t ms = 1550; ms <= 1600; ms += 50)
        left = turner.update(stick(0, 0), ms);
    expect(!left.holding && left.tilt == tilt, "a second and a half on, the spin is back");
    expect(turner.update(stick(0, 0), 2000).tilt == 0, "put away and shown again: upright");
}

void the_gyro_and_the_mouse_turn_it() {
    ItemTurner turner;
    TurnInputs inputs;
    inputs.gyro = {30.0f, 20.0f};
    const ItemTurn gyro = turner.update(inputs, 0);
    expect(gyro.holding && gyro.right_step == 30 && gyro.tilt == 20, "the pad turned left and back: right and down");
    inputs.gyro = {};
    inputs.mouse = {-12.5f, 5.0f};
    const ItemTurn mouse = turner.update(inputs, 30);
    expect(mouse.right_step == -12 && mouse.tilt == 25, "the mouse adds to it");
    expect(turner.update(inputs, 60).right_step == -13, "fractions are carried");
}

void it_comes_back_upright() {
    ItemTurner turner;
    TurnInputs inputs;
    inputs.mouse = {0, 1000};
    turner.update(inputs, 0);
    s32 tilt = 1000;
    for (int draw = 0; draw < 9; ++draw)
        tilt = turner.ease_tilt_back();
    expect(tilt >= 0 && tilt < 32, "nine draws of the way back take the tip off");
}

void a_tip_is_about_the_cameras_right() {
    const ItemAngles same = item_angles_tipped({10, 20, 30}, 500, 0);
    expect(same.x == 10 && same.y == 20 && same.z == 30, "no tip: the game's angles");
    // Facing the item's own front, the tip is its x angle.
    const ItemAngles front = item_angles_tipped({0, 700, 0}, 700, 300);
    expect(front.x == 300 && front.y == 700 && front.z == 0, "square to the camera: all in x");
    // Side on, it is a roll.
    const ItemAngles side = item_angles_tipped({0, 1024, 0}, 0, 300);
    expect(side.x == 0 && side.y == 1024 && (side.z == 300 || side.z == 4096 - 300), "side on: all in z");
}

void switched_off() {
    ItemTurner off(ItemTurnOptions{false, 2000.0f});
    off.update(stick(1, 1), 0);
    const ItemTurn turn = off.update(stick(1, 1), 50);
    expect(!turn.holding && turn.tilt == 0, "off: never holding");
}
} // namespace

int main() {
    a_grip_holds_it_still();
    the_stick_turns_and_tips();
    let_go_it_waits_then_spins();
    the_gyro_and_the_mouse_turn_it();
    it_comes_back_upright();
    a_tip_is_about_the_cameras_right();
    switched_off();
    if (failures == 0)
        std::printf("item turn: all passed\n");
    return failures == 0 ? 0 : 1;
}
