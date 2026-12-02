#ifndef KF_PLATFORM_KEY_BINDINGS_H
#define KF_PLATFORM_KEY_BINDINGS_H

// The keyboard's and the gamepad's bindings: which keys (SDL key names, "K",
// "Space", "Left") and gamepad buttons (SDL's names: "a" the bottom face
// button, "b", "x", "y", "dpup", "leftshoulder", "back", "lefttrigger"...)
// press which pad button. The defaults, unless settings.json's controls.keys or
// controls.buttons names a pad button: then that button takes exactly the
// player's list, e.g.
//     "controls": {"keys": {"cross": ["K", "Space"]}, "buttons": {"circle": ["a"], "cross": ["b"]}}
// No SDL here, so it tests on its own; the host turns names into inputs.

#include <kf/platform/controls.h>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kf {
// The pad buttons by their settings names: "up", "down", "left", "right",
// "triangle", "circle", "cross", "square", "l1", "l2", "r1", "r2", "start", "select".
std::optional<Action> pad_action_named(std::string_view name);
const char *pad_action_name(Action action);

// A pad button's settings name to the player's key names.
using KeyLists = std::map<std::string, std::vector<std::string>>;

struct KeyBinding {
    std::string name; // an SDL key or gamepad button name
    Action action;
};
// The defaults with the player's lists in place of theirs. With mouse look the
// mouse turns, so A and D strafe (L1, R1); without it they turn.
std::vector<KeyBinding> key_bindings(const KeyLists &player, bool mouse_look);
// The gamepad's defaults with the player's lists in place of theirs; the
// triggers are named "lefttrigger" and "righttrigger".
std::vector<KeyBinding> button_bindings(const KeyLists &player);
}

#endif // KF_PLATFORM_KEY_BINDINGS_H
