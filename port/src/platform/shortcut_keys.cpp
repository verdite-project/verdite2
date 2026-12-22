#include <kf/platform/shortcut_keys.h>

#include <algorithm>
#include <array>

namespace kf {
namespace {
struct KeyRow {
    std::string_view name;
    ShortcutKey does;
    std::array<const char *, 2> defaults;
};
constexpr std::array<KeyRow, 10> rows = {{
    {"weapon", {ShortcutPress::swap_weapon}, {"1", "R"}},
    {"spell", {ShortcutPress::swap_spell}, {"2", "T"}},
    {"next", {ShortcutPress::next_hotkey}, {"3"}},
    {"previous", {ShortcutPress::previous_hotkey}, {"4"}},
    {"use", {ShortcutPress::use_hotkey}, {"Backspace"}},
    {"hotkey1", {std::nullopt, 0}, {}},
    {"hotkey2", {std::nullopt, 1}, {}},
    {"hotkey3", {std::nullopt, 2}, {}},
    {"hotkey4", {std::nullopt, 3}, {}},
    {"hotkey5", {std::nullopt, 4}, {}},
}};
} // namespace

bool shortcut_key_named(std::string_view name) {
    return std::ranges::find(rows, name, &KeyRow::name) != rows.end();
}

ShortcutKeys shortcut_keys(const KeyLists &player) {
    ShortcutKeys keys;
    for (const KeyRow &row : rows)
        if (const auto chosen = player.find(std::string(row.name)); chosen != player.end())
            for (const std::string &key : chosen->second)
                keys.emplace(key, row.does);
    for (const KeyRow &row : rows)
        if (!player.contains(std::string(row.name)))
            for (const char *key : row.defaults)
                if (key)
                    keys.emplace(key, row.does);
    return keys;
}

std::vector<std::string> shortcut_keys_for(const KeyLists &player, std::string_view name) {
    std::vector<std::string> keys;
    if (const auto *row = std::ranges::find(rows, name, &KeyRow::name); row != rows.end())
        for (const auto &[key, does] : shortcut_keys(player))
            if (does == row->does)
                keys.push_back(key);
    return keys;
}
} // namespace kf
