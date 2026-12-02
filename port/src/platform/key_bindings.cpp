#include <kf/platform/key_bindings.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace kf {
namespace {
constexpr std::array<const char *, static_cast<std::size_t>(Action::count)> action_names = {
    "up", "down", "left", "right", "triangle", "circle", "cross", "square",
    "l1", "l2", "r1", "r2", "start", "select"};

struct DefaultKey {
    const char *key;
    Action action;
};
// A direct pad layout; the game decides what each button means.
constexpr std::array<DefaultKey, 18> default_keys = {{
    {"Up", Action::pad_up}, {"Down", Action::pad_down}, {"Left", Action::pad_left}, {"Right", Action::pad_right},
    {"W", Action::pad_up}, {"S", Action::pad_down},
    {"I", Action::pad_triangle}, {"L", Action::pad_circle}, {"K", Action::pad_cross}, {"J", Action::pad_square},
    {"Q", Action::pad_l1}, {"E", Action::pad_r1}, {"1", Action::pad_l2}, {"3", Action::pad_r2},
    {"Return", Action::pad_start}, {"Space", Action::pad_cross}, {"Backspace", Action::pad_select},
    {"Escape", Action::pad_triangle},
}};
} // namespace

std::optional<Action> pad_action_named(std::string_view name) {
    const auto at = std::find(action_names.begin(), action_names.end(), name);
    if (at == action_names.end())
        return std::nullopt;
    return static_cast<Action>(at - action_names.begin());
}

const char *pad_action_name(Action action) {
    const auto index = static_cast<std::size_t>(action);
    return index < action_names.size() ? action_names[index] : "";
}

std::vector<KeyBinding> key_bindings(const KeyLists &player, bool mouse_look) {
    std::vector<KeyBinding> bindings;
    const auto chosen = [&](Action action) { return player.count(pad_action_name(action)) != 0; };
    for (const auto &key : default_keys)
        if (!chosen(key.action))
            bindings.push_back({key.key, key.action});
    const Action a_action = mouse_look ? Action::pad_l1 : Action::pad_left;
    const Action d_action = mouse_look ? Action::pad_r1 : Action::pad_right;
    if (!chosen(a_action))
        bindings.push_back({"A", a_action});
    if (!chosen(d_action))
        bindings.push_back({"D", d_action});
    for (const auto &[name, keys] : player)
        if (const auto action = pad_action_named(name))
            for (const auto &key : keys)
                bindings.push_back({key, *action});
    return bindings;
}
} // namespace kf
