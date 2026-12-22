#ifndef KF_PLATFORM_KEY_BINDINGS_H
#define KF_PLATFORM_KEY_BINDINGS_H

// The keyboard's, the mouse's and the gamepad's bindings: which keys (SDL key names, "F",
// "Space", "Left"), mouse buttons ("Mouse Left") and gamepad buttons (SDL's names: "a" the
// bottom face button, "b", "x", "y", "dpup", "leftshoulder", "back", "lefttrigger"...)
// press which pad button. The defaults are main's (its patches/KeyLayout.cs), unless
// settings.json's controls.keys or controls.buttons names a pad button: then that button
// takes exactly the player's list, e.g.
//     "controls": {"keys": {"cross": ["E", "Mouse Middle"]}, "buttons": {"circle": ["a"], "cross": ["b"]}}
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
// mouse turns, so A and D strafe (L1, R1); without it they turn, and the mouse
// buttons press nothing.
std::vector<KeyBinding> key_bindings(const KeyLists &player, bool mouse_look);
// The gamepad's defaults with the player's lists in place of theirs; the
// triggers are named "lefttrigger" and "righttrigger".
std::vector<KeyBinding> button_bindings(const KeyLists &player);

// A mouse button's name in those lists, by its number (1 left, 2 middle, 3 right, 4 and 5 the
// thumb's); "" and none for what is not one.
std::string_view mouse_button_name(unsigned button);
std::optional<unsigned> mouse_button_named(std::string_view name);
}

#endif // KF_PLATFORM_KEY_BINDINGS_H
