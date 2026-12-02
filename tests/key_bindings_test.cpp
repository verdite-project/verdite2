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
    expect(keys_for(defaults, Action::pad_cross) == std::vector<std::string>{"K", "Space"}, "cross: K and Space");
    expect(keys_for(defaults, Action::pad_l1) == std::vector<std::string>{"A", "Q"}, "mouse look: A strafes");
    expect(keys_for(key_bindings({}, false), Action::pad_left) == std::vector<std::string>{"A", "Left"},
           "no mouse look: A turns");
    const auto mine = key_bindings({{"cross", {"F"}}, {"l1", {"Z"}}}, true);
    expect(keys_for(mine, Action::pad_cross) == std::vector<std::string>{"F"}, "a named button takes only its keys");
    expect(keys_for(mine, Action::pad_l1) == std::vector<std::string>{"Z"}, "and A no longer strafes left");
    expect(keys_for(mine, Action::pad_square) == std::vector<std::string>{"J"}, "others keep the defaults");
    const auto pads = button_bindings({});
    expect(keys_for(pads, Action::pad_cross) == std::vector<std::string>{"a"}, "gamepad: a is Cross");
    expect(keys_for(pads, Action::pad_l2) == std::vector<std::string>{"leftstick", "lefttrigger"}, "L2: stick and trigger");
    const auto swapped = button_bindings({{"cross", {"b"}}, {"circle", {"a"}}});
    expect(keys_for(swapped, Action::pad_cross) == std::vector<std::string>{"b"} &&
               keys_for(swapped, Action::pad_circle) == std::vector<std::string>{"a"},
           "gamepad: Cross and Circle swapped");
    expect(pad_action_named("select") == Action::pad_select && !pad_action_named("jump"), "names");
    if (failures == 0)
        std::printf("key bindings: all passed\n");
    return failures == 0 ? 0 : 1;
}
