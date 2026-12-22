#ifndef KF_PLATFORM_BINDING_ROWS_H
#define KF_PLATFORM_BINDING_ROWS_H

// The player's controls as rows to change: what each pad button, shortcut and
// the map have now, defaults and all, and putting a control in one of a row's
// slots or taking it out. A control does one thing: given to a row, it leaves
// the others it shares a device with. Changes Settings only, so it tests on its
// own; the settings window (port/src/interface) shows the rows.

#include <kf/platform/settings.h>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kf {
enum class BindingList : u8 {
    keys,      // controls.keys: keyboard and mouse
    buttons,   // controls.buttons: the gamepad
    shortcuts, // controls.shortcut_keys
    map_key,   // controls.map_key: one row, one slot
};
struct BindingRow {
    BindingList list;
    std::string_view name;  // in settings.json: "cross"
    std::string_view label; // "Cross"
    std::string_view does;  // in King's Field, by default: "use, open; confirm"
};
[[nodiscard]] std::span<const BindingRow> binding_rows();
// The row's settings.json path: "controls.keys.cross".
[[nodiscard]] std::string binding_id(const BindingRow &row);
[[nodiscard]] const BindingRow *binding_row(std::string_view id); // null when there is none

inline constexpr std::size_t binding_slots = 3; // at most, a row
[[nodiscard]] std::size_t binding_capacity(const BindingRow &row);
[[nodiscard]] std::vector<std::string> bound_controls(const Settings &settings, const BindingRow &row);
// Into the slot, in place of what it had; past the last, added. Nothing when
// the row is full.
void bind_control(Settings &settings, const BindingRow &row, std::size_t slot, std::string_view control);
void unbind_control(Settings &settings, const BindingRow &row, std::size_t slot);
// The list's defaults again.
void reset_bindings(Settings &settings, BindingList list);
} // namespace kf

#endif // KF_PLATFORM_BINDING_ROWS_H
