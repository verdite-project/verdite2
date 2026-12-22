#include <kf/platform/loadout.h>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <utility>

namespace kf {
namespace {
constexpr int spell_ids = 20, item_ids = 120;

// The next number of a comma-separated line, which loses it.
std::optional<int> take_number(std::string_view &line) {
    const std::size_t end = std::min(line.find(','), line.size());
    const std::string_view field = line.substr(0, end);
    line.remove_prefix(std::min(end + 1, line.size()));
    int number = 0;
    const auto [stop, error] = std::from_chars(field.data(), field.data() + field.size(), number);
    if (error != std::errc{} || stop != field.data() + field.size())
        return std::nullopt;
    return number;
}

std::string_view take_line(std::string_view &text) {
    const std::size_t end = std::min(text.find('\n'), text.size());
    std::string_view line = text.substr(0, end);
    text.remove_prefix(std::min(end + 1, text.size()));
    if (line.ends_with('\r'))
        line.remove_suffix(1);
    return line;
}

u8 id_from(std::optional<int> number, int count) {
    return number && *number >= 0 && *number < count ? static_cast<u8>(*number) : nothing_held;
}

std::string number_of(u8 id) { return id == nothing_held ? "-1" : std::to_string(id); }

void read_hands(std::string_view line, Loadout &loadout) {
    std::array<int, 5> fields{};
    for (int &field : fields) {
        const auto number = take_number(line);
        if (!number)
            return;
        field = *number;
    }
    loadout.right = Hand(fields[0], id_from(fields[1], item_ids));
    loadout.left = Hand(fields[2], id_from(fields[3], spell_ids));
    loadout.current = fields[4] >= 0 && fields[4] < hotkey_count ? fields[4] : 0;
}
} // namespace

std::optional<u8> Hand::swap(u8 equipped) {
    if (away_ == equipped)
        return std::nullopt;
    const u8 taken = away_;
    away_ = equipped;
    out_ = 1 - out_;
    return taken;
}

bool Hand::assign(int slot, u8 id, u8 equipped) {
    if (slot == out_) {
        if (id != nothing_held && id == away_)
            away_ = equipped; // the two trade places
        return true;
    }
    if (id != nothing_held && id == equipped)
        out_ = slot; // what is out moves to the slot asked for
    else
        away_ = id;
    return false;
}

Held Loadout::held(int hotkey, Held select) const {
    if (hotkey == 0)
        return select;
    return hotkey > 0 && hotkey < hotkey_count ? hotkeys[static_cast<std::size_t>(hotkey)] : Held{};
}

bool Loadout::step(int steps, Held select) {
    const int direction = steps < 0 ? hotkey_count - 1 : 1;
    int at = current;
    for (int left = std::abs(steps); left > 0; --left)
        for (int away = 1; away < hotkey_count; ++away) {
            const int next = (at + direction * away) % hotkey_count;
            if (held(next, select).empty())
                continue;
            at = next;
            break;
        }
    return std::exchange(current, at) != at;
}

bool Loadout::worth_keeping() const { return *this != Loadout{}; }

std::string hotkeys_text(const Loadout &loadout) {
    std::string text;
    for (std::size_t i = 1; i < loadout.hotkeys.size(); ++i)
        text += number_of(loadout.hotkeys[i].spell) + "," + number_of(loadout.hotkeys[i].item) + "\n";
    return text;
}

std::string hands_text(const Loadout &loadout) {
    const auto hand = [](const Hand &of) { return std::to_string(of.out()) + "," + number_of(of.away()) + ","; };
    return hand(loadout.right) + hand(loadout.left) + std::to_string(loadout.current) + "\n";
}

Loadout loadout_from(std::string_view hotkeys, std::string_view hands) {
    Loadout loadout;
    for (std::size_t i = 1; i < loadout.hotkeys.size(); ++i) {
        std::string_view line = take_line(hotkeys);
        const auto spell = take_number(line);
        const auto item = take_number(line);
        if (!spell || !item)
            continue;
        Held &held = loadout.hotkeys[i];
        held.spell = id_from(spell, spell_ids);
        if (held.spell == nothing_held)
            held.item = id_from(item, item_ids);
    }
    read_hands(take_line(hands), loadout);
    return loadout;
}
} // namespace kf
