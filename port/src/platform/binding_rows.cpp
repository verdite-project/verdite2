#include <kf/platform/binding_rows.h>

#include <algorithm>
#include <array>

namespace kf {
namespace {
using enum BindingList;
// Main's table, and its order (the runtime's InputSettingsSection,
// patches/settings/InputSection.cs).
constexpr std::array<BindingRow, 39> rows = {{
    {keys, "cross", "Cross", "use, open; confirm"},
    {keys, "circle", "Circle", "the in-game menu"},
    {keys, "square", "Square", "attack"},
    {keys, "triangle", "Triangle", "cast"},
    {keys, "l1", "L1", "strafe left"},
    {keys, "r1", "R1", "strafe right"},
    {keys, "l2", "L2", "look up"},
    {keys, "r2", "R2", "look down"},
    {keys, "start", "Start", ""},
    {keys, "select", "Select", "second spell or item"},
    {keys, "up", "Up", "walk forward"},
    {keys, "down", "Down", "walk back"},
    {keys, "left", "Left", "turn left"},
    {keys, "right", "Right", "turn right"},
    {map_key, "map_key", "Map", "opens the map you carry"},
    {buttons, "cross", "Cross", "use, open; confirm"},
    {buttons, "circle", "Circle", "the in-game menu"},
    {buttons, "square", "Square", "attack"},
    {buttons, "triangle", "Triangle", "cast"},
    {buttons, "l1", "L1", "strafe left"},
    {buttons, "r1", "R1", "strafe right"},
    {buttons, "l2", "L2", "look up"},
    {buttons, "r2", "R2", "look down"},
    {buttons, "start", "Start", ""},
    {buttons, "select", "Select", "second spell or item"},
    {buttons, "up", "Up", "walk forward"},
    {buttons, "down", "Down", "walk back"},
    {buttons, "left", "Left", "turn left"},
    {buttons, "right", "Right", "turn right"},
    {shortcuts, "weapon", "Swap weapon", "the right hand's other weapon"},
    {shortcuts, "spell", "Swap spell", "the left hand's other spell"},
    {shortcuts, "next", "Next hotkey", "chooses, does not use"},
    {shortcuts, "previous", "Previous hotkey", "chooses, does not use"},
    {shortcuts, "use", "Use hotkey", "the one chosen"},
    {shortcuts, "hotkey1", "Hotkey 1", "chooses and uses it"},
    {shortcuts, "hotkey2", "Hotkey 2", "chooses and uses it"},
    {shortcuts, "hotkey3", "Hotkey 3", "chooses and uses it"},
    {shortcuts, "hotkey4", "Hotkey 4", "chooses and uses it"},
    {shortcuts, "hotkey5", "Hotkey 5", "chooses and uses it"},
}};

std::vector<std::string> names_for(const std::vector<KeyBinding> &bindings, std::string_view name) {
    std::vector<std::string> names;
    for (const KeyBinding &binding : bindings)
        if (pad_action_name(binding.action) == name)
            names.push_back(binding.name);
    return names;
}

void set_bound(Settings &settings, const BindingRow &row, std::vector<std::string> controls) {
    const std::string name(row.name);
    switch (row.list) {
    case keys: settings.keys[name] = std::move(controls); break;
    case buttons: settings.buttons[name] = std::move(controls); break;
    case shortcuts: settings.shortcuts.keys[name] = std::move(controls); break;
    case map_key: settings.map_key = controls.empty() ? std::string() : controls.front(); break;
    }
}

// Whether one control cannot be in both. Shortcuts' keys may be the pad's too:
// they win while Shortcuts is on.
bool share_controls(BindingList a, BindingList b) {
    const auto family = [](BindingList list) { return list == map_key ? keys : list; };
    return family(a) == family(b);
}

void take_from_others(Settings &settings, const BindingRow &taker, std::string_view control) {
    for (const BindingRow &row : rows) {
        if (&row == &taker || !share_controls(row.list, taker.list))
            continue;
        std::vector<std::string> held = bound_controls(settings, row);
        if (std::erase(held, control) > 0)
            set_bound(settings, row, std::move(held));
    }
}
} // namespace

std::span<const BindingRow> binding_rows() { return rows; }

std::string binding_id(const BindingRow &row) {
    std::string id = "controls.";
    switch (row.list) {
    case keys: id += "keys."; break;
    case buttons: id += "buttons."; break;
    case shortcuts: id += "shortcut_keys."; break;
    case map_key: break;
    }
    return id.append(row.name);
}

const BindingRow *binding_row(std::string_view id) {
    const auto *found = std::ranges::find_if(rows, [id](const BindingRow &row) { return binding_id(row) == id; });
    return found == rows.end() ? nullptr : found;
}

std::size_t binding_capacity(const BindingRow &row) { return row.list == map_key ? 1 : binding_slots; }

std::vector<std::string> bound_controls(const Settings &settings, const BindingRow &row) {
    switch (row.list) {
    case keys: return names_for(key_bindings(settings.keys, settings.mouse.enabled), row.name);
    case buttons: return names_for(button_bindings(settings.buttons), row.name);
    case shortcuts: return shortcut_keys_for(settings.shortcuts.keys, row.name);
    case map_key: break;
    }
    return settings.map_key.empty() ? std::vector<std::string>{} : std::vector{settings.map_key};
}

void bind_control(Settings &settings, const BindingRow &row, std::size_t slot, std::string_view control) {
    std::vector<std::string> held = bound_controls(settings, row);
    if (slot >= held.size() && held.size() >= binding_capacity(row))
        return;
    if (slot < held.size())
        held[slot] = control;
    else
        held.emplace_back(control);
    for (std::size_t other = held.size(); other-- > 0;) // it was in this row already: once is enough
        if (held[other] == control && other != std::min(slot, held.size() - 1))
            held.erase(held.begin() + static_cast<std::ptrdiff_t>(other));
    take_from_others(settings, row, control);
    set_bound(settings, row, std::move(held));
}

void unbind_control(Settings &settings, const BindingRow &row, std::size_t slot) {
    std::vector<std::string> held = bound_controls(settings, row);
    if (slot >= held.size())
        return;
    held.erase(held.begin() + static_cast<std::ptrdiff_t>(slot));
    set_bound(settings, row, std::move(held));
}

void reset_bindings(Settings &settings, BindingList list) {
    switch (list) {
    case keys: settings.keys.clear(); break;
    case buttons: settings.buttons.clear(); break;
    case shortcuts: settings.shortcuts.keys.clear(); break;
    case map_key: settings.map_key = Settings{}.map_key; break;
    }
}
} // namespace kf
