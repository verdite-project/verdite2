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
// Square swings, so it has the thumb; Cross uses what is in front; Triangle casts; Circle opens the menu and backs
// out of it. Looking up and down is the mouse's alone, so L2 and R2 have no key.
constexpr std::array<DefaultKey, 16> default_keys = {{
    {"W", Action::pad_up}, {"Up", Action::pad_up}, {"S", Action::pad_down}, {"Down", Action::pad_down},
    {"Left", Action::pad_left}, {"Right", Action::pad_right}, {"Space", Action::pad_square},
    {"Mouse Left", Action::pad_square}, {"F", Action::pad_cross}, {"Mouse Middle", Action::pad_cross},
    {"Q", Action::pad_triangle}, {"Mouse Right", Action::pad_triangle}, {"Tab", Action::pad_circle},
    {"Escape", Action::pad_circle}, {"Return", Action::pad_start},
    {"Right Shift", Action::pad_select},
}};
constexpr std::array<std::string_view, 5> mouse_buttons = {"Mouse Left", "Mouse Middle", "Mouse Right", "Mouse Back",
                                                           "Mouse Forward"};
// A PlayStation pad's layout on a modern gamepad.
constexpr std::array<DefaultKey, 14> default_buttons = {{
    {"dpup", Action::pad_up}, {"dpdown", Action::pad_down}, {"dpleft", Action::pad_left},
    {"dpright", Action::pad_right}, {"y", Action::pad_triangle}, {"b", Action::pad_circle},
    {"a", Action::pad_cross}, {"x", Action::pad_square}, {"leftshoulder", Action::pad_l1},
    {"rightshoulder", Action::pad_r1}, {"start", Action::pad_start}, {"back", Action::pad_select},
    {"lefttrigger", Action::pad_l2}, {"righttrigger", Action::pad_r2},
}};

void add_player_lists(std::vector<KeyBinding> &bindings, const KeyLists &player) {
    for (const auto &[name, inputs] : player)
        if (const auto action = pad_action_named(name))
            for (const auto &input : inputs)
                bindings.push_back({input, *action});
}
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
    add_player_lists(bindings, player);
    if (!mouse_look)
        std::erase_if(bindings, [](const KeyBinding &binding) { return mouse_button_named(binding.name).has_value(); });
    return bindings;
}

std::vector<KeyBinding> button_bindings(const KeyLists &player) {
    std::vector<KeyBinding> bindings;
    for (const auto &button : default_buttons)
        if (player.count(pad_action_name(button.action)) == 0)
            bindings.push_back({button.key, button.action});
    add_player_lists(bindings, player);
    return bindings;
}

std::string_view mouse_button_name(unsigned button) {
    return button >= 1 && button <= mouse_buttons.size() ? mouse_buttons[button - 1] : std::string_view{};
}

std::optional<unsigned> mouse_button_named(std::string_view name) {
    const auto at = std::ranges::find(mouse_buttons, name);
    if (at == mouse_buttons.end())
        return std::nullopt;
    return static_cast<unsigned>(at - mouse_buttons.begin()) + 1;
}
} // namespace kf
