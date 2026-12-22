// Unit tests for the keyboard bindings (port/include/kf/platform/key_bindings.h).
#include <kf/platform/key_bindings.h>

#include <algorithm>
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

std::vector<std::string> keys_for(const std::vector<KeyBinding> &bindings, Action action) {
    std::vector<std::string> keys;
    for (const auto &binding : bindings)
        if (binding.action == action)
            keys.push_back(binding.name);
    std::sort(keys.begin(), keys.end());
    return keys;
}
} // namespace

int main() {
    const auto defaults = key_bindings({}, true);
    expect(keys_for(defaults, Action::pad_cross) == std::vector<std::string>{"F", "Mouse Middle"}, "cross: F and the middle button");
    expect(keys_for(defaults, Action::pad_l1) == std::vector<std::string>{"A"}, "mouse look: A strafes");
    expect(keys_for(key_bindings({}, false), Action::pad_left) == std::vector<std::string>{"A", "Left"},
           "no mouse look: A turns");
    expect(keys_for(defaults, Action::pad_square) == std::vector<std::string>{"Mouse Left", "Space"}, "square attacks");
    expect(keys_for(defaults, Action::pad_circle) == std::vector<std::string>{"Escape", "Tab"}, "circle: the menu");
    expect(keys_for(defaults, Action::pad_l2).empty(), "looking up is the mouse's");
    expect(keys_for(key_bindings({}, false), Action::pad_square) == std::vector<std::string>{"Space"},
           "no mouse look: no mouse buttons");
    expect(mouse_button_named("Mouse Left") == 1u && mouse_button_name(3) == "Mouse Right" && mouse_button_name(0).empty() &&
               mouse_button_name(6).empty() && !mouse_button_named("Left"),
           "mouse button names");
    const auto mine = key_bindings({{"cross", {"E"}}, {"l1", {"Z"}}}, true);
    expect(keys_for(mine, Action::pad_cross) == std::vector<std::string>{"E"}, "a named button takes only its keys");
    expect(keys_for(mine, Action::pad_l1) == std::vector<std::string>{"Z"}, "and A no longer strafes left");
    expect(keys_for(mine, Action::pad_square) == std::vector<std::string>{"Mouse Left", "Space"}, "others keep the defaults");
    const auto pads = button_bindings({});
    expect(keys_for(pads, Action::pad_cross) == std::vector<std::string>{"a"}, "gamepad: a is Cross");
    expect(keys_for(pads, Action::pad_l2) == std::vector<std::string>{"lefttrigger"}, "L2: the trigger");
    const auto swapped = button_bindings({{"cross", {"b"}}, {"circle", {"a"}}});
    expect(keys_for(swapped, Action::pad_cross) == std::vector<std::string>{"b"} &&
               keys_for(swapped, Action::pad_circle) == std::vector<std::string>{"a"},
           "gamepad: Cross and Circle swapped");
    expect(pad_action_named("select") == Action::pad_select && !pad_action_named("jump"), "names");
    if (failures == 0)
        std::printf("key bindings: all passed\n");
    return failures == 0 ? 0 : 1;
}
