#include <kf/text/letter_case.h>

#include <algorithm>
#include <array>
#include <span>

namespace kf::text {
namespace {
using Words = std::span<const std::u16string_view>;
constexpr auto kept_words =
    std::to_array<std::u16string_view>({u"HUD", u"HD", u"HP", u"MP", u"HP/MP", u"STR", u"MAG", u"CRT", u"NPC", u"CD",
                                        u"RAM", u"II", u"III", u"IV", u"VI", u"VII"});
constexpr auto small_words =
    std::to_array<std::u16string_view>({u"A", u"AND", u"AS", u"AT", u"FOR", u"OF", u"ON", u"THE", u"TO"});
// What only the memory card's messages say.
constexpr auto sentence_words =
    std::to_array<std::u16string_view>({u"ACCESS", u"CARD", u"CANNOT", u"CHECKING", u"ENOUGH", u"ERROR!", u"FORMAT?",
                                        u"FORMATTED", u"PLEASE", u"REMOVE", u"TURN"});
constexpr auto sentence_continuations = std::to_array<std::u16string_view>({u"AND", u"CARD", u"IN", u"WITHOUT"});
constexpr auto names_in_messages =
    std::to_array<std::u16string_view>({u"DRAGON", u"GRASS", u"HARRIS'S", u"PILLAR", u"TEO'S", u"VERDITE", u"WIND"});

bool is_one_of(Words words, std::u16string_view word) { return std::ranges::find(words, word) != words.end(); }
bool is_digit(char16_t c) { return c >= u'0' && c <= u'9'; }
bool is_capital(char16_t c) { return c >= u'A' && c <= u'Z'; }
char16_t lowered(char16_t c) { return is_capital(c) ? static_cast<char16_t>(c - u'A' + u'a') : c; }

void lower(std::span<char16_t> word) { std::ranges::transform(word, word.begin(), lowered); }

// PER-PIXEL: each part has its capital; an apostrophe starts none.
void capitalize(std::span<char16_t> word) {
    bool first = true;
    for (char16_t &c : word) {
        if (!first)
            c = lowered(c);
        first = c == u'-' || c == u'/' || c == u'(' || (first && !is_capital(c));
    }
}

// 1440P and X1.25: the letter beside the number is small.
void lower_beside_number(std::span<char16_t> word) {
    if (word.front() == u'X')
        word.front() = u'x';
    if (word.back() == u'P')
        word.back() = u'p';
}

enum class Style { title, sentence };
struct Setting {
    Style style;
    bool starts; // the first word is a sentence's or a title's first
    Words names; // that keep their capital in a sentence
};

void set_word(std::span<char16_t> word, const Setting &setting, bool first) {
    const std::u16string_view capitals(word.data(), word.size());
    if (is_one_of(kept_words, capitals))
        return;
    if (std::ranges::any_of(word, is_digit)) {
        lower_beside_number(word);
        return;
    }
    const bool small =
        setting.style == Style::title ? is_one_of(small_words, capitals) : !is_one_of(setting.names, capitals);
    if (small && !(first && setting.starts))
        lower(word);
    else
        capitalize(word);
}

std::u16string set_words(std::u16string_view capitals, const Setting &setting) {
    std::u16string text(capitals);
    bool first = true;
    for (auto at = text.begin(); at != text.end();) {
        const auto start = std::find_if(at, text.end(), [](char16_t c) { return c != u' '; });
        at = std::find(start, text.end(), u' ');
        if (start != at)
            set_word({start, at}, setting, first);
        first = first && start == at;
    }
    return text;
}

// Whether a word of the label is one of these; or its first, with first_only.
bool has_word(std::u16string_view label, Words words) {
    while (!label.empty()) {
        const std::size_t end = std::min(label.find(u' '), label.size());
        if (is_one_of(words, label.substr(0, end)))
            return true;
        label.remove_prefix(std::min(end + 1, label.size()));
    }
    return false;
}
std::u16string_view first_word(std::u16string_view label) {
    label.remove_prefix(std::min(label.find_first_not_of(u' '), label.size()));
    return label.substr(0, label.find(u' '));
}
} // namespace

std::u16string label_in_normal_case(std::u16string_view capitals) {
    if (!has_word(capitals, sentence_words))
        return set_words(capitals, {Style::title, true, {}});
    // The card's messages run over lines, each a label.
    const bool starts = !is_one_of(sentence_continuations, first_word(capitals));
    return set_words(capitals, {Style::sentence, starts, {}});
}

std::u16string message_in_normal_case(std::u16string_view capitals) {
    if (capitals == u"GOLD") // after its number
        return u"gold";
    return set_words(capitals, {Style::sentence, true, names_in_messages});
}
} // namespace kf::text
