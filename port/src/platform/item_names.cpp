#include <kf/platform/item_names.h>

#include <array>
#include <cstddef>

namespace kf {
namespace {
constexpr unsigned char glyph_end = 0xFF;
constexpr unsigned char letter_count = 26;

struct GlyphCharacter {
    unsigned char code;
    char character;
};
// Every code in the name table that is not a letter.
constexpr std::array<GlyphCharacter, 5> punctuation = {{{0x31, ','}, {0x32, '\''}, {0x38, '!'}, {0x3A, '?'}, {0x7F, ' '}}};

// Our labels, for the runs in the order the US table has them; the game has none.
constexpr std::array<const char *, 12> run_labels = {
    "Swords and axes", "Enchanted blades and bows", "Helms", "Armour", "Shields", "Gauntlets", "Boots", "Accessories",
    "Maps, stones and potions", "Quest items and crystals", "Keys", "Gates, keys and ammunition"};

char character_of(unsigned char code) {
    if (code < letter_count)
        return static_cast<char>('A' + code);
    for (const auto &entry : punctuation)
        if (entry.code == code)
            return entry.character;
    return '#'; // a code the table is not known to use
}
} // namespace

std::string item_name(std::span<const unsigned char> glyphs) {
    std::string name;
    for (const unsigned char code : glyphs) {
        if (code == glyph_end)
            break;
        name += character_of(code);
    }
    return name == "A" ? "" : name; // the placeholder
}

std::vector<ItemCategory> item_categories(std::span<const std::string> names) {
    std::vector<ItemCategory> runs;
    bool in_run = false;
    for (std::size_t id = 0; id < names.size(); ++id) {
        const int number = static_cast<int>(id);
        if (names[id].empty()) {
            in_run = false;
            continue;
        }
        if (!in_run)
            runs.push_back({"", number, number});
        in_run = true;
        runs.back().last = number;
    }
    // Another table (another release) is named by its ids rather than mislabelled.
    for (std::size_t i = 0; i < runs.size(); ++i)
        runs[i].label = runs.size() == run_labels.size()
                            ? run_labels[i]
                            : "Items " + std::to_string(runs[i].first) + " to " + std::to_string(runs[i].last);
    return runs;
}
} // namespace kf
