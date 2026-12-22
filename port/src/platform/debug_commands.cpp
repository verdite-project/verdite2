#include <kf/platform/debug_commands.h>
#include <kf/platform/debug_tools.h>
#include <kf/platform/game_bridge.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <optional>
#include <span>
#include <string>

namespace kf {
namespace {
constexpr int switch_count = static_cast<int>(DebugSwitch::count);

std::optional<int> whole_number(const std::string &text) {
    int number = 0;
    const char *end = text.data() + text.size();
    const auto [stopped, error] = std::from_chars(text.data(), end, number);
    if (error != std::errc{} || stopped != end)
        return std::nullopt;
    return number;
}

// "" when the debug tools can act, else the error to answer with.
std::string refusal() {
    if (!debug_tools_enabled())
        return verdite::json_error("the debug tools are off (debug.enabled in settings.json)");
    if (!kf_game_player().in_area)
        return verdite::json_error("no area is loaded");
    return "";
}

std::string do_debug(verdite::AgentArgs) {
    std::string switches;
    for (int i = 0; i < switch_count; ++i) {
        const auto which = static_cast<DebugSwitch>(i);
        switches += (i ? "," : "") + verdite::json_quote(debug_switch_name(which)) + ":" +
                    (debug_switch_on(which) ? "true" : "false");
    }
    std::string marks;
    for (const auto &bookmark : debug_bookmarks())
        marks += (marks.empty() ? "" : ",") +
                 (bookmark ? "[" + std::to_string(bookmark->x) + "," + std::to_string(bookmark->y) + "," +
                                 std::to_string(bookmark->z) + "]"
                           : std::string("null"));
    return verdite::json_ok("debug", std::string(",\"enabled\":") + (debug_tools_enabled() ? "true" : "false") +
                                         ",\"switches\":{" + switches + "},\"bookmarks\":[" + marks +
                                         "],\"status\":" + verdite::json_quote(debug_status()));
}

std::string do_debugset(verdite::AgentArgs args) {
    if (const std::string why = refusal(); !why.empty())
        return why;
    if (args.size() != 2 || (args[1] != "on" && args[1] != "off"))
        return verdite::json_error("debugset <switch> <on|off>");
    for (int i = 0; i < switch_count; ++i)
        if (const auto which = static_cast<DebugSwitch>(i); args[0] == debug_switch_name(which)) {
            debug_set_switch(which, args[1] == "on");
            return verdite::json_ok("debugset");
        }
    return verdite::json_error("no such switch; debug lists them");
}

struct DebugAction {
    const char *name;
    std::size_t numbers; // how many follow the name
    const char *usage;
    void (*run)(std::span<const int>);
};
using Numbers = std::span<const int>;
constexpr std::array<DebugAction, 14> actions = {{
    {"film", 0, "film", [](Numbers) { debug_toggle_film_mode(); }},
    {"save", 1, "save <bookmark 1..4>", [](Numbers n) { debug_save_bookmark(n[0] - 1); }},
    {"restore", 1, "restore <bookmark 1..4>", [](Numbers n) { debug_restore_bookmark(n[0] - 1); }},
    {"clear", 1, "clear <bookmark 1..4>", [](Numbers n) { debug_clear_bookmark(n[0] - 1); }},
    {"moveto", 3, "moveto <x> <y> <z>", [](Numbers n) { debug_move_to(n[0], n[1], n[2]); }},
    {"snap", 0, "snap", [](Numbers) { debug_snap_to_floor(); }},
    {"entry", 0, "entry", [](Numbers) { debug_return_to_entry(); }},
    {"heal", 0, "heal", [](Numbers) { debug_full_heal(); }},
    {"cure", 0, "cure", [](Numbers) { debug_cure_conditions(); }},
    {"levelup", 1, "levelup <times>", [](Numbers n) { debug_level_up(n[0]); }},
    {"recalculate", 0, "recalculate", [](Numbers) { debug_recalculate(); }},
    {"give", 2, "give <item> <times>", [](Numbers n) { debug_give_item(n[0], n[1]); }},
    {"giveall", 0, "giveall", [](Numbers) { debug_give_all_items(); }},
    {"clearitems", 0, "clearitems", [](Numbers) { debug_clear_items(); }},
}};

std::string action_usages() {
    std::string usages;
    for (const auto &action : actions)
        usages += (usages.empty() ? "" : ", ") + std::string(action.usage);
    return usages;
}

std::string do_debugdo(verdite::AgentArgs args) {
    if (const std::string why = refusal(); !why.empty())
        return why;
    const auto action = std::find_if(actions.begin(), actions.end(), [&](const DebugAction &entry) {
        return !args.empty() && args[0] == entry.name && args.size() == entry.numbers + 1;
    });
    if (action == actions.end())
        return verdite::json_error("debugdo <action>: " + action_usages());
    std::array<int, 3> numbers{};
    for (std::size_t i = 0; i < action->numbers; ++i) {
        const auto number = whole_number(args[i + 1]);
        if (!number)
            return verdite::json_error(std::string(action->usage) + ": whole numbers");
        numbers[i] = *number;
    }
    action->run(Numbers(numbers).first(action->numbers));
    return verdite::json_ok("debugdo");
}

std::string do_stats(verdite::AgentArgs) {
    if (const std::string why = refusal(); !why.empty())
        return why;
    std::string fields;
    for (const DebugStat &row : debug_stats())
        fields += (fields.empty() ? "" : ",") + verdite::json_quote(row.key) + ":" +
                  std::to_string(kf_game_debug_stat(row.stat));
    return verdite::json_ok("stats", ",\"stats\":{" + fields + "}");
}

std::string do_setstat(verdite::AgentArgs args) {
    if (const std::string why = refusal(); !why.empty())
        return why;
    const auto amount = args.size() == 2 ? whole_number(args[1]) : std::nullopt;
    if (!amount)
        return verdite::json_error("setstat <stat> <amount>");
    for (const DebugStat &row : debug_stats())
        if (args[0] == row.key) {
            debug_set_stat(row.stat, *amount);
            return verdite::json_ok("setstat");
        }
    return verdite::json_error("no such stat; stats lists them");
}

std::string do_items(verdite::AgentArgs) {
    if (const std::string why = refusal(); !why.empty())
        return why;
    std::string categories;
    for (const ItemCategory &category : debug_item_categories()) {
        std::string items;
        for (int item = category.first; item <= category.last; ++item)
            items += (items.empty() ? "" : ",") + std::string("[") + std::to_string(item) + "," +
                     verdite::json_quote(debug_item_names()[static_cast<std::size_t>(item)]) + "," +
                     std::to_string(kf_game_debug_item_count(item)) + "]";
        categories += (categories.empty() ? "" : ",") + verdite::json_quote(category.label) + ":[" + items + "]";
    }
    return verdite::json_ok("items", ",\"items\":{" + categories + "}");
}
} // namespace

std::vector<verdite::AgentCommand> debug_commands() {
    return {
        {"debug", "debug - the debug tools' switches, bookmarks and last result", do_debug},
        {"debugset", "debugset <switch> <on|off> - flip one of the debug tools' switches", do_debugset},
        {"debugdo", "debugdo <action> - at the player's next update: " + action_usages(), do_debugdo},
        {"stats", "stats - the character, field by field", do_stats},
        {"setstat", "setstat <stat> <amount> - change one of them", do_setstat},
        {"items", "items - every item by category, as [id, name, count held]", do_items},
    };
}
} // namespace kf
