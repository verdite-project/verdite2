#include <kf/text/font.h>

#include <algorithm>

namespace kf::text {
namespace {
constexpr char16_t blank = u' ';

template <typename Key> const int *override_for(const std::map<Key, int> &overrides, const Key &key) {
    const auto at = overrides.find(key);
    return at == overrides.end() ? nullptr : &at->second;
}
} // namespace

Font::Font(int cell_width, int cell_height, GlyphMap glyphs, SpacingRules rules)
    : cell_width_(cell_width), cell_height_(cell_height), tallest_(cell_height), glyphs_(std::move(glyphs)),
      rules_(std::move(rules)) {
    for (const auto &[letter, glyph] : glyphs_) {
        inks_[letter] = ink_of(glyph);
        tallest_ = std::max(tallest_, glyph.height);
    }
}

Font::Ink Font::ink_of(const Glyph &glyph) {
    Ink ink;
    int leftmost = glyph.width, rightmost = -1;
    for (int y = 0; y < glyph.height; ++y) {
        int first = -1, last = -1;
        for (int x = 0; x < glyph.width; ++x) {
            if (glyph.at(x, y) == 0)
                continue;
            if (first < 0)
                first = x;
            last = x;
        }
        ink.first.push_back(first);
        ink.last.push_back(last);
        if (first < 0)
            continue;
        leftmost = std::min(leftmost, first);
        rightmost = std::max(rightmost, last);
    }
    if (rightmost >= 0) {
        ink.left = leftmost;
        ink.width = rightmost - leftmost + 1;
    }
    return ink;
}

const Glyph *Font::glyph(char16_t letter) const {
    const auto at = glyphs_.find(letter);
    return at == glyphs_.end() ? nullptr : &at->second;
}

int Font::left(char16_t letter) const {
    if (const int *own = override_for(rules_.left, letter))
        return *own;
    const auto ink = inks_.find(letter);
    return ink == inks_.end() ? 0 : ink->second.left;
}

int Font::width(char16_t letter) const {
    const auto ink = inks_.find(letter);
    return ink == inks_.end() ? cell_width_ - 1 : ink->second.width;
}

int Font::advance(char16_t letter) const {
    if (letter == blank)
        return rules_.space;
    const int *own = override_for(rules_.advance, letter);
    return own ? *own : width(letter) + rules_.gap;
}

// The clear columns between two letters' ink at their closest, a row's
// neighbours counted so they do not touch corner to corner.
int Font::room_between(const Ink &first, const Ink &second) const {
    const int rows = static_cast<int>(std::min(first.last.size(), second.first.size()));
    int room = rules_.max_kern;
    for (int row = 0; row < rows; ++row) {
        const int last = first.last[static_cast<std::size_t>(row)];
        if (last < 0)
            continue;
        const int right = first.left + first.width - 1 - last;
        for (int beside = std::max(row - 1, 0); beside <= std::min(row + 1, rows - 1); ++beside)
            if (const int start = second.first[static_cast<std::size_t>(beside)]; start >= 0)
                room = std::min(room, right + start - second.left);
    }
    return room;
}

int Font::kern(char16_t first, char16_t second) const {
    if (first == blank || second == blank)
        return 0;
    if (const int *own = override_for(rules_.kern, std::pair(first, second)))
        return *own;
    const int *clear_first = override_for(rules_.clear, first), *clear_second = override_for(rules_.clear, second);
    if (clear_first || clear_second) {
        const int wanted = std::max(clear_first ? *clear_first : 0, clear_second ? *clear_second : 0);
        return std::max(0, wanted - (advance(first) - width(first)));
    }
    const auto a = inks_.find(first), b = inks_.find(second);
    if (rules_.max_kern <= 0)
        return 0;
    if (a == inks_.end() || b == inks_.end())
        return -rules_.max_kern;
    return -room_between(a->second, b->second);
}

PlacedLine Font::place(std::u16string_view line) const {
    PlacedLine placed;
    int pen = 0;
    for (std::size_t i = 0; i < line.size(); ++i) {
        placed.ink_x.push_back(pen);
        if (line[i] != blank)
            placed.width = pen + width(line[i]);
        pen += advance(line[i]) + (i + 1 < line.size() ? kern(line[i], line[i + 1]) : 0);
    }
    return placed;
}
} // namespace kf::text
