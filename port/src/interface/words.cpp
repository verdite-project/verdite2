#include "words.h"

#include <array>
#include <cstddef>
#include <utility>

namespace kf {
namespace {
constexpr std::string_view mark = "{}";

std::string_view next_line(std::string_view &rest) {
    const std::size_t end = rest.find('\n');
    std::string_view line = rest.substr(0, end);
    rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    if (line.ends_with('\r'))
        line.remove_suffix(1);
    return line;
}

std::vector<std::string> split_at_marks(std::string_view text) {
    std::vector<std::string> parts;
    for (std::size_t at = text.find(mark); at != std::string_view::npos; at = text.find(mark)) {
        parts.emplace_back(text.substr(0, at));
        text.remove_prefix(at + mark.size());
    }
    parts.emplace_back(text);
    return parts;
}
} // namespace

Words::Words(std::string_view table, InterfaceLanguage language) {
    if (language == InterfaceLanguage::english)
        return;
    const auto column = static_cast<std::size_t>(language);
    std::array<std::string_view, 3> block; // the English, then each language in the enum's order
    std::size_t lines = 0;
    while (!table.empty()) {
        const std::string_view line = next_line(table);
        if (line.starts_with('#'))
            continue;
        if (line.empty()) {
            lines = 0;
            continue;
        }
        if (lines < block.size())
            block[lines] = line;
        if (++lines != block.size())
            continue;
        std::vector<std::string> english = split_at_marks(block[0]), said = split_at_marks(block[column]);
        if (english.size() != said.size())
            continue;
        if (english.size() == 1)
            whole_.emplace(block[0], block[column]);
        else
            patterns_.push_back({std::move(english), std::move(said)});
    }
}

std::optional<std::string> Words::said(std::string_view english) const {
    if (const auto found = whole_.find(english); found != whole_.end())
        return found->second;
    for (const Pattern &pattern : patterns_)
        if (auto text = filled(pattern, english))
            return text;
    return std::nullopt;
}

std::optional<std::string> Words::filled(const Pattern &pattern, std::string_view english) const {
    if (!english.starts_with(pattern.english.front()))
        return std::nullopt;
    english.remove_prefix(pattern.english.front().size());
    std::string text = pattern.said.front();
    for (std::size_t part = 1; part < pattern.english.size(); ++part) {
        const std::string &after = pattern.english[part];
        const bool last = part + 1 == pattern.english.size();
        if (last && !english.ends_with(after))
            return std::nullopt;
        const std::size_t end = last ? english.size() - after.size() : english.find(after);
        if (end == std::string_view::npos || end == 0)
            return std::nullopt;
        const std::string_view held = english.substr(0, end);
        const auto own = whole_.find(held);
        text.append(own == whole_.end() ? held : std::string_view(own->second)).append(pattern.said[part]);
        english.remove_prefix(end + after.size());
    }
    return text;
}
} // namespace kf
