#include <kf/text/japanese_font.h>
#include <kf/text/menu_text.h>

#include <algorithm>
#include <array>
#include <utility>

namespace kf::text {
namespace {
// The page's characters, sixteen to a row, read off the page by main (its
// patches/japanese/JapaneseGlyphs.cs). A space is a cell with no name here.
constexpr std::array<std::u16string_view, 17> page_rows = {
    u"アイウエオカキクケコサシスセソタ", u"チツテトナニヌネノハヒフヘホマミ", u"ムメモヤユヨワンラリルレロー  ",
    u"ァィゥェォッャュョ・▶っ    ",     u"あいうえおかきくけこさしすせそた", u"ちつてとなにぬねのはひふへほまみ",
    u"むめもやゆよわんらりるれろを士笛", u"装備使売買捨武器魔法防具盾頭胴腕", u"足剣経験値状態矢毒攻撃力体水晶薬",
    u"草消回復竜王兜実月星太陽輪鎧指握", u"紫電雷撃鍵海賊鐘地図炎幻杖瓶真理", u"鏡涙牢坑夫教僧兵神殿石土風光火羽",
    u"導師髑髏像正常重針国個数敏霊屋作", u"御金銀深淵効果音楽表示方向所持戦", u"              歩行",
    u"      一日巨人首森霧除波 ",     u"複製鑑定聞交換切打刺聖容量  源"};

// Voiced kana, each after its plain one, and the half-voiced.
constexpr std::u16string_view voiced =
    u"ガカギキグクゲケゴコザサジシズスゼセゾソダタヂチヅツデテドトバハビヒブフベヘボホヴウ"
    u"がかぎきぐくげけごこざさじしずすぜせぞそだたぢちづつでてどとばはびひぶふべへぼほ";
constexpr std::u16string_view half_voiced = u"パハピヒプフペヘポホぱはぴひぷふぺへぽほ";

struct LatinCell {
    u16 cell;
    char16_t character;
};
constexpr std::array<LatinCell, 21> latin_cells = {{{0xE0, u'N'}, {0xE1, u'E'}, {0xE2, u'W'}, {0xE3, u'H'},
                                                    {0xE4, u'M'}, {0xE5, u'P'}, {0xE6, u'1'}, {0xE7, u'2'},
                                                    {0xE8, u'3'}, {0xE9, u'4'}, {0xEA, u'5'}, {0xEB, u'6'},
                                                    {0xEC, u'7'}, {0xED, u'8'}, {0xF0, u'O'}, {0xF1, u'n'},
                                                    {0xF2, u'O'}, {0xF3, u'f'}, {0xF4, u'f'}, {0x10D, u'C'},
                                                    {0x10E, u'D'}}};

std::optional<u16> cell_of(char16_t character) {
    for (std::size_t row = 0; row < page_rows.size(); ++row)
        if (const std::size_t at = page_rows[row].find(character); at != std::u16string_view::npos)
            return static_cast<u16>((row * 16) + at);
    return std::nullopt;
}

// The plain kana of an accented one.
std::optional<char16_t> plain_of(std::u16string_view pairs, char16_t accented) {
    for (std::size_t i = 0; i + 1 < pairs.size(); i += 2)
        if (pairs[i] == accented)
            return pairs[i + 1];
    return std::nullopt;
}

std::optional<u16> code_of(char16_t character) {
    if (character >= u' ' && character <= u'~')
        return static_cast<u16>(latin_character | character);
    u16 accent = 0;
    if (const auto plain = plain_of(voiced, character)) {
        character = *plain;
        accent = voiced_mark;
    } else if (const auto half = plain_of(half_voiced, character)) {
        character = *half;
        accent = half_voiced_mark;
    }
    const auto cell = cell_of(character);
    return cell ? std::optional(static_cast<u16>(*cell | accent)) : std::nullopt;
}

// Whether the US page has nothing at a cell: past the port's added letters, and
// clear of the blank its space is drawn from.
bool is_free(const IndexedImage &us_page, const FontCell &cell) {
    constexpr int letters_right = 128, letters_bottom = 105;
    constexpr int blank_x = 120, blank_y = 105; // of menu_space_cell
    if (cell.x < letters_right && cell.y < letters_bottom)
        return false;
    if (cell.x < blank_x + menu_cell_width && cell.x + letter_cell_width > blank_x &&
        cell.y < blank_y + menu_cell_height && cell.y + japanese_cell_size > blank_y)
        return false;
    for (int y = 0; y < japanese_cell_size; ++y)
        for (int x = 0; x < letter_cell_width; ++x)
            if (us_page.at(cell.x + x, cell.y + y) != 0)
                return false;
    return true;
}

IndexedImage in_palette(const IndexedImage &page, const Palette &palette) {
    std::array<u8, 16> map{};
    for (std::size_t i = 1; i < map.size(); ++i)
        map[i] = nearest_colour(palette, rgb_of(page.palette[i]));
    IndexedImage mapped = page;
    std::ranges::transform(mapped.pixels, mapped.pixels.begin(), [&map](u8 pixel) { return map[pixel & 15]; });
    return mapped;
}
} // namespace

std::optional<JapaneseCodes> japanese_codes(std::u16string_view text) {
    JapaneseCodes codes;
    for (const char16_t character : text) {
        const auto code = code_of(character);
        if (!code)
            return std::nullopt;
        codes.push_back(*code);
    }
    return codes;
}

std::optional<char16_t> latin_of(u16 code) {
    if ((code & latin_character) != 0)
        return static_cast<char16_t>(code & 0x7F);
    const auto at = std::ranges::find(latin_cells, code, &LatinCell::cell);
    return at != latin_cells.end() ? std::optional(at->character) : std::nullopt;
}

JapaneseLetters::JapaneseLetters(const IndexedImage &us_page, const IndexedImage &japanese_page)
    : letters_(in_palette(japanese_page, us_page.palette)) {
    constexpr int page_size = 256, strip_x = 240; // the number strip is not to be touched
    if (us_page.width != page_size || us_page.height != page_size)
        return;
    for (int y = 0; y + japanese_cell_size <= page_size; y += japanese_cell_size)
        for (int x = 0; x + letter_cell_width <= strip_x; x += letter_cell_width)
            if (is_free(us_page, {x, y}))
                cells_.push_back({{x, y}});
}

JapaneseLetters::Drawn JapaneseLetters::letter(int cell, long vblank) {
    if (const auto held = std::ranges::find(cells_, cell, &Cell::letter); held != cells_.end()) {
        held->used_at = vblank;
        return {held->at};
    }
    const auto oldest = std::ranges::min_element(
        cells_, {}, [](const Cell &own) { return std::pair(own.letter >= 0, own.used_at); });
    if (oldest == cells_.end())
        return {};
    oldest->letter = cell;
    oldest->used_at = vblank;
    return {oldest->at, true};
}

IndexedImage JapaneseLetters::pixels(int cell) const {
    IndexedImage image{letter_cell_width, japanese_cell_size,
                       std::vector<u8>(std::size_t{letter_cell_width} * japanese_cell_size), letters_.palette};
    const int left = (cell % 16) * japanese_cell_size, top = (cell / 16) * japanese_cell_size;
    if (cell < 0 || left + japanese_cell_size > letters_.width || top + japanese_cell_size > letters_.height)
        return image;
    for (int y = 0; y < japanese_cell_size; ++y)
        for (int x = 0; x < japanese_cell_size; ++x)
            image.at(x, y) = letters_.at(left + x, top + y);
    return image;
}

void JapaneseLetters::forget() {
    for (Cell &cell : cells_)
        cell.letter = -1;
}
} // namespace kf::text
