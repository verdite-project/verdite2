#ifndef KF_PLATFORM_ITEM_NAMES_H
#define KF_PLATFORM_ITEM_NAMES_H

// The game's own item names, out of its glyph rows (one code a character, in
// the game's font), and the categories its table falls into: ids it does not
// use hold a placeholder, and each run of ids between two is one category.
// No game calls, so it tests on its own.

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kf {
// A glyph row as text, "" for a placeholder (an unused id).
std::string item_name(std::span<const unsigned char> glyphs);

struct ItemCategory {
    std::string label;
    int first, last; // item ids
};
// names[id] is each id's item_name.
std::vector<ItemCategory> item_categories(std::span<const std::string> names);
}

#endif // KF_PLATFORM_ITEM_NAMES_H
