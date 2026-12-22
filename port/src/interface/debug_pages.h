#ifndef KF_INTERFACE_DEBUG_PAGES_H
#define KF_INTERFACE_DEBUG_PAGES_H

// The debug panel's pages, main's KF2 Debug: what each shows of the running
// game, as RML, and what its controls do, over kf/platform/debug_tools.h. How
// the panel is moved about and typed into is debug_panel.cpp's.
//
// The controls' actions, as data-action and data-value:
//   switch <name>   one of debug_tools.h's switches turned over
//   option <id>     a switch of the settings turned over (debug.*)
//   do <id>         a button
//   fold <heading>  a heading opened or shut
//   type <id>       a number to be typed over
//   less, more <id> a number a step down or up
// and data-hover "tip" <id>, for the line at the panel's foot. Game thread.

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace kf {
enum class DebugPage : unsigned char { cheats, attributes, items, warp, state, keys, count };
const char *debug_page_name(DebugPage page);

// What the panel itself remembers, between the player's presses.
struct DebugPanelState {
    std::set<std::string, std::less<>> folded_open = {"Character"}; // the headings that are open
    std::string item_search;
    bool held_items_only = false;
    int x = 0, y = 0, z = 0; // the Warp page's place to go to
    int region = 0;
    std::string typing; // the number being typed over, by its id; "" for none
};

// The page as it is now; the number being typed over is an <input id="typed">.
std::string debug_page_rml(DebugPage page, const DebugPanelState &state);

// One of the panel's numbers, by its id: what it is, and setting it, within
// its range. Nothing for an id no page has.
struct DebugNumber {
    double value = 0, least = 0, most = 0, step = 1;
    const char *format = "%.0f";
    std::function<void(double)> set;
};
std::optional<DebugNumber> debug_number(std::string_view id, DebugPanelState &state);
// Typed text as that number: nothing when it is no number.
std::optional<double> debug_typed_number(std::string_view text);

// A press on anything but a number. False when nothing has that name.
bool debug_press(std::string_view action, std::string_view value, DebugPanelState &state);

// What a control does, for the line at the foot; "" when it says enough itself.
std::string_view debug_tip(std::string_view id);
} // namespace kf

#endif // KF_INTERFACE_DEBUG_PAGES_H
