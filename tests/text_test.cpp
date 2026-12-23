// Unit tests for the port's lettering: fonts, disc pictures, menu labels, the
// short messages and their words (port/include/kf/text).
#include <kf/text/character_map.h>
#include <kf/text/disc_fonts.h>
#include <kf/text/disc_text.h>
#include <kf/text/font.h>
#include <kf/text/hud_text.h>
#include <kf/text/menu_text.h>
#include <kf/text/picture_text.h>
#include <kf/text/retranslation.h>
#include <kf/text/letter_case.h>
#include <kf/text/picture_reader.h>

#include <algorithm>
#include <cstdio>
#include <string>

namespace {
using namespace kf::text;
using kf::u16;
using kf::u32;
using kf::u8;
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

// A cell with a filled box of ink in it.
Glyph box(int width, int height, int left, int ink_width) {
    Glyph glyph{width, height, std::vector<u8>(static_cast<std::size_t>(width * height))};
    for (int y = 0; y < height; ++y)
        for (int x = left; x < left + ink_width; ++x)
            glyph.pixels[(static_cast<std::size_t>(y) * width) + x] = 232;
    return glyph;
}

// Every letter a box 4 wide a pixel in, but i: 1 wide.
Font box_font(int width, int height) {
    GlyphMap glyphs;
    for (char16_t c = u'!'; c <= u'z'; ++c)
        glyphs[c] = box(width, height, 1, 4);
    glyphs[u'i'] = box(width, height, 3, 1);
    return {width, height, std::move(glyphs), {}};
}

void test_font() {
    const Font font = box_font(8, 15);
    expect(font.left(u'i') == 3 && font.width(u'i') == 1 && font.advance(u'i') == 2, "a letter is measured by its ink");
    expect(font.kern(u'a', u'b') == 0, "boxes side by side have no room to close");
    const PlacedLine line = font.place(u"ai a");
    expect(line.ink_x == std::vector<int>({0, 5, 7, 11}) && line.width == 15, "ink, gap, space");

    // An overhang: T's bar over a's low box.
    Glyph bar = box(8, 15, 0, 7), stem = box(8, 15, 0, 3);
    for (std::size_t i = std::size_t{8} * 3; i < bar.pixels.size(); ++i)
        bar.pixels[i] = i % 8 == 3 ? 232 : 0;
    std::fill_n(stem.pixels.begin(), 8 * 6, u8{0});
    SpacingRules rules;
    rules.max_kern = 2;
    const Font kerned(8, 15, {{u'T', bar}, {u'a', stem}}, rules);
    expect(kerned.kern(u'T', u'a') == -2, "a pair with room is pulled together");
    rules.clear[u'a'] = 2;
    const Font clear(8, 15, {{u'T', bar}, {u'a', stem}}, rules);
    expect(clear.kern(u'T', u'a') == 1, "a letter kept clear is pushed out instead");
    rules.kern[{u'T', u'a'}] = -5;
    expect(Font(8, 15, {{u'T', bar}, {u'a', stem}}, rules).kern(u'T', u'a') == -5, "a pair's own kerning wins");
}

void test_spacing_json() {
    const auto rules = read_spacing(R"({"gap": 2, "advance": {"i": 3,}, "kern": {"Te": -1, "x": 4}, "space": 1e9,})", {});
    expect(rules && rules->gap == 2 && rules->space == 4, "an absurd number is left at the default");
    expect(rules && rules->advance.at(u'i') == 3 && rules->kern.size() == 1, "tables, with trailing commas");
    const auto quoted = read_spacing(R"({"about": "a, } \" ]", "gap": 3})", {});
    expect(quoted && quoted->gap == 3, "text in quotes is not touched");
    expect(!read_spacing("not json", {}), "not JSON");
}

void put_pixel(RgbImage &image, int x, int y, u8 red, u8 green, u8 blue) {
    const auto at = ((static_cast<std::size_t>(y) * image.width) + x) * 3;
    image.pixels[at] = red;
    image.pixels[at + 1] = green;
    image.pixels[at + 2] = blue;
}

RgbImage two_framed_cells() {
    RgbImage image{24, 12, std::vector<u8>(std::size_t{24} * 12 * 3)};
    for (const int left : {1, 12}) {
        for (int x = left; x <= left + 9; ++x)
            for (const int y : {1, 10})
                put_pixel(image, x, y, 0, 170, 60);
        for (int y = 1; y <= 10; ++y)
            for (const int x : {left, left + 9})
                put_pixel(image, x, y, 0, 170, 60);
        put_pixel(image, left + 2, 4, 232, 232, 232);
    }
    return image;
}

void test_character_map() {
    const RgbImage image = two_framed_cells();
    const auto glyphs = read_character_map(image, "", {u"ab", nullptr});
    expect(glyphs && glyphs->size() == 2 && glyphs->at(u'a').width == 8 && glyphs->at(u'b').at(1, 2) == 232,
           "the frames are the cells");
    const auto listed = read_character_map(
        image, R"({"letters": [{"char": "\u2190", "x": 2, "y": 2, "w": 4, "h": 4}, {"char": "z", "x": 90, "y": 2, "w": 4, "h": 4},
               {"char": "y", "x": 2, "y": 2, "w": 1000000, "h": 1000000}]})",
        {u"abc", nullptr});
    expect(listed && listed->size() == 1 && listed->contains(u'←'), "else the listed places, inside the picture");
    expect(!read_character_map(image, "", {u"abc", nullptr}), "neither");
    expect(!read_character_map({1000, 1000, {}}, "", {u"ab", nullptr}), "a picture without its pixels");
}

void put16(std::vector<u8> &bytes, unsigned value) {
    bytes.push_back(static_cast<u8>(value));
    bytes.push_back(static_cast<u8>(value >> 8));
}

std::vector<u8> block(unsigned x, unsigned y, unsigned words, unsigned rows, u8 fill) {
    std::vector<u8> bytes;
    for (int copy = 0; copy < 2; ++copy)
        for (const unsigned value : {x, y, words, rows})
            put16(bytes, value);
    bytes.insert(bytes.end(), static_cast<std::size_t>(words) * rows * 2, fill);
    return bytes;
}

void test_disc_pages() {
    std::vector<u8> entry = block(576, 509, 16, 1, 0x11);
    const std::vector<u8> page = block(832, 256, 2, 3, 0x21);
    entry.insert(entry.end(), page.begin(), page.end());
    const auto found = video_block(entry, 832, 256);
    expect(found && found->width == 8 && found->height == 3 && found->pixels[0] == 1 && found->pixels[1] == 2 &&
               found->palette[5] == 0x1111,
           "a block with the palette before it, the left pixel low");
    expect(!video_block(entry, 704, 256), "no such block");
    entry.resize(entry.size() - 1);
    expect(!video_block(entry, 832, 256), "a block cut short");

    std::vector<u8> table(disc_sector_bytes);
    table[0] = 3; // entries: sectors 1..3, none, backwards
    table[2] = 1, table[4] = 3, table[6] = 3, table[8] = 2;
    const auto run = archive_extent(table, 0);
    expect(run && run->first == 1 && run->count == 2, "an archive's entry");
    expect(!archive_extent(table, 1) && !archive_extent(table, 2) && !archive_extent(table, 3), "empty, broken, past");
    table[0] = table[1] = 0xFF;
    expect(!archive_extent(table, 5000), "a table longer than its sector");
}

std::vector<u8> small_tim() {
    std::vector<u8> tim;
    const auto put32 = [&tim](u32 value) { put16(tim, value & 0xFFFF), put16(tim, value >> 16); };
    put32(0x10), put32(8), put32(44), put32(0), put32(0);
    for (int i = 0; i < 16; ++i)
        put16(tim, 0);
    put32(12 + 8), put32(0), put16(tim, 2), put16(tim, 2);
    tim.insert(tim.end(), 8, 0);
    return tim;
}

void test_tim() {
    std::vector<u8> tim = small_tim();
    const auto layout = tim_layout(tim);
    expect(layout && layout->width == 8 && layout->height == 2 && layout->pixels_at == 64, "a 4-bit picture");
    tim.pop_back();
    expect(!tim_layout(tim) && !tim_layout({}), "cut short");
}

void test_pictures() {
    const Font font = box_font(8, 14);
    const LineSetting dialogue{font, PictureStyle::dialogue, LetterSpacing::proportional};
    expect(picture_lines(u"aa bb\ncc", dialogue).size() == 2, "a line break stays");
    expect(picture_lines(std::u16string(90, u'a'), dialogue).size() == 2, "a word wider than a line is cut");
    const LineSetting card{font, PictureStyle::card, LetterSpacing::proportional};
    const auto lines = picture_lines(u"aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa aaaa", card);
    expect(lines.size() == 2 && lines[0].size() == lines[1].size(), "a card's lines are balanced");
    expect(picture_style(talk_archive, 5) == PictureStyle::dialogue &&
               picture_style(item_archive, 300) == PictureStyle::dialogue &&
               picture_style(item_archive, 520) == PictureStyle::card,
           "styles by entry");

    IndexedImage picture{picture_size, picture_size, std::vector<u8>(65536, 3), {}};
    picture.palette[7] = 0x7FFF;
    std::fill_n(picture.pixels.begin(), 100, u8{7});
    const std::vector<u8> drawn = letter_picture(picture, u"i", dialogue);
    expect(std::ranges::count(drawn, 7) == 14 && std::ranges::count(drawn, 3) == 65536 - 14,
           "the letter in the old letters' colour on the old background");
    std::ranges::fill(picture.pixels, u8{0});
    expect(letter_picture(picture, u"i", dialogue).size() == 65536, "an empty picture");
}

void test_letter_case() {
    expect(label_in_normal_case(u"SHORT SWORD") == u"Short Sword", "a name");
    expect(label_in_normal_case(u"  THE STAFF OF A KING'S-HAND ") == u"  The Staff of a King's-Hand ", "small words, spaces");
    expect(label_in_normal_case(u"DISPLAY HP/MP") == u"Display HP/MP" && label_in_normal_case(u"MP") == u"MP" && label_in_normal_case(u"HUD AT EDGES") == u"HUD at Edges",
           "words kept");
    expect(label_in_normal_case(u"X1.25") == u"x1.25" && label_in_normal_case(u"1440P") == u"1440p", "numbers");
    expect(label_in_normal_case(u"ARROW FOR THE BOW") == u"Arrow for the Bow", "a small word inside");
    expect(label_in_normal_case(u"CHECK THE RAM CARD") == u"Check the RAM card" &&
               label_in_normal_case(u"IN THIS CARD") == u"in this card",
           "the memory card's sentences, over two lines");
    expect(message_in_normal_case(u"A SOLDIER OF VERDITE") == u"A soldier of Verdite" &&
               message_in_normal_case(u"GOLD") == u"gold",
           "short messages");
    expect(label_in_normal_case(u"").empty() && label_in_normal_case(u"   ") == u"   ", "nothing to change");
}

// The disc's own letters are not here, so what the reader does with real ones is checked in play.
void test_reader_refuses() {
    IndexedImage picture{picture_size, picture_size, std::vector<u8>(65536, 3), {}};
    expect(!read_picture(picture), "an empty picture");
    for (int y = 100; y < 140; ++y)
        for (int x = 20; x < 60; ++x)
            picture.at(x, y) = static_cast<u8>((x * y) % 3);
    expect(!read_picture(picture), "a drawing");
    expect(read_hud_page({16, 16, std::vector<u8>(256), {}})[0].empty(), "a page too small");
    expect(read_hud_page({256, 256, std::vector<u8>(65536), {}})[35].empty(), "a page with nothing on it");
}

void test_labels() {
    const Font font = box_font(8, 15);
    const auto letters = lay_label(font, u"AB C", LabelSpaces::indent, LetterSpacing::proportional);
    expect(letters.size() == 3 && letters[0].x == 0 && letters[1].x == 5 && letters[2].x == 14 && letters[2].cell == 2,
           "letters by their ink, the first where the console has it");
    const auto columns = lay_label(font, u" AB", LabelSpaces::indent, LetterSpacing::fixed);
    expect(columns.size() == 2 && columns[0].x == 7 && columns[1].x == 14, "the console's columns");
    // Digits' ink ends at 5; a label of 4 cells ends there in the last: 21 + 5.
    const auto right = lay_label(font, u"  AB", LabelSpaces::align_right, LetterSpacing::proportional);
    expect(right.size() == 2 && right[1].x + 5 == 26, "spaces that align right");
    const auto condition = lay_label(font, u"AB", LabelSpaces::condition, LetterSpacing::proportional);
    expect(condition.size() == 2 && condition[1].x + 5 == 68, "the Condition column");
    expect(lay_label(font, u"   ", LabelSpaces::indent, LetterSpacing::proportional).empty(), "only spaces");
}

void test_cells() {
    expect(menu_cell(u'A') == 0 && menu_cell(u'9') == 0x29 && menu_cell(u'?') == 0x3A && menu_cell(u'z') == 0x5A &&
               menu_cell(u'→') == 0x63 && menu_cell(u' ') == 0x7F && !menu_cell(u'é'),
           "characters to cells");
    for (int cell = 0; cell < 0x80; ++cell)
        if (const auto character = menu_character(static_cast<u8>(cell)))
            expect(menu_cell(*character) == cell, "and back");
    const PagePatch digits = menu_digits_patch(box_font(8, 15), {16, 16, std::vector<u8>(256), {}});
    expect(digits.image.pixels.size() == std::size_t{16} * 150, "a page too small is not read past");
}

void test_hud() {
    HudMessages messages{};
    messages[0] = u"i", messages[21] = u"i", messages[1] = u"aaaaaaaaaa aaaaaaaaaa aaaaaaaaaa";
    const IndexedImage page = letter_hud_page(messages, box_font(8, 15), {}, {}, LetterSpacing::proportional);
    const auto inked = [&](int x, int y) { return page.at(x, y) != 0; };
    expect(inked(63, 0) && !inked(62, 0), "centred");
    expect(inked(128, 42), "GOLD from the left, after its number");
    expect(inked(0, 14) && !inked(127, 14), "a message too wide stays in its cell");
}


void test_retranslation() {
    const auto key = [](const PictureWords &picture) { return (picture.archive * 1000) + picture.entry; };
    expect(std::ranges::is_sorted(retranslated_pictures(), {}, key), "pictures in order, to be searched");
    expect(retranslated_hud_messages().size() == hud_message_count, "messages");
    for (const LabelWords &label : retranslated_labels())
        expect(label.us.size() <= menu_label_cells && label.words.size() < menu_label_cells &&
                   std::ranges::all_of(label.words, [](char16_t c) { return menu_cell(c).has_value(); }),
               "a label the menus can draw");
    // A cell for every letter is the widest a line can be set.
    const Font dialogue(8, 14, {}, {}), sign(9, 17, {}, {});
    for (const PictureWords &picture : retranslated_pictures()) {
        const bool card = picture_style(picture.archive, picture.entry) == PictureStyle::card;
        const LineSetting setting{card ? sign : dialogue, card ? PictureStyle::card : PictureStyle::dialogue,
                                  LetterSpacing::fixed};
        const std::size_t most_lines = card ? 15 : 18;
        expect(picture_lines(picture.words, setting).size() <= most_lines, "the words fit their picture");
    }
    const PictureWords *words = picture_words(retranslated_pictures(), item_archive, 545);
    expect(words && words->words == u"Laboratory", "a picture's words");
    expect(!picture_words(retranslated_pictures(), item_archive, 5000), "one with none");
    expect(retranslated_label(u"CHOP", LabelPlace::elsewhere) == u"Strike", "a label");
    expect(retranslated_label(u"QUIT", LabelPlace::window) == u"Quit Game", "a menu's own");
    expect(retranslated_label(u"QUIT", LabelPlace::elsewhere) == u"Quit", "the same words elsewhere");
    expect(!retranslated_label(u"CHOPS", LabelPlace::elsewhere), "an unknown label");
}

// ---- the disc's own letters ----

// Everywhere a light pixel on every even row and a dark one on every odd; no colour as common as the background.
IndexedImage striped_picture() {
    IndexedImage picture{256, 256, std::vector<u8>(std::size_t{256} * 256, 0), {}};
    picture.palette[1] = 0x7FFF;
    picture.palette[2] = 0x3DEF;
    for (int y = 0; y < 256; ++y)
        for (int x = y % 4; x < 256; x += 4)
            picture.at(x, y) = y % 2 == 0 ? 1 : 2;
    return picture;
}

void test_disc_fonts() {
    IndexedImage page{256, 256, std::vector<u8>(std::size_t{256} * 256, 7), {}};
    page.at(8, 0) = 9; // the corner of B's cell
    const auto fonts = cut_disc_fonts([](PictureArchive, int) { return striped_picture(); }, page);
    expect(fonts.has_value(), "the letters are cut");
    if (!fonts)
        return;
    const Glyph &letter = fonts->dialogue.at(u'A');
    expect(letter.width == 8 && letter.height == 14, "a dialogue cell");
    expect(std::ranges::count(letter.pixels, u8{232}) + std::ranges::count(letter.pixels, u8{112}) == 28,
           "inks in greys by their brightness");
    expect(fonts->sign.at(u'→').width == 18, "an arrow is two cells");
    expect(fonts->dialogue.contains(u';') && fonts->dialogue.at(u',').at(2, 9) == 179, "the comma is touched up");
    expect(fonts->menu.at(u'B').at(0, 0) == 9 && fonts->menu.at(u'A').at(0, 0) == 7, "the menu's cells");
    expect(std::ranges::all_of(fonts->menu.at(u'a').pixels, [](u8 ink) { return ink == 0 || ink == 1 || ink == 12 || ink == 15; }),
           "its lower case in its colours");

    expect(!cut_disc_fonts([](PictureArchive, int) { return std::nullopt; }, page), "no pictures");
    const auto one_blank = [](PictureArchive archive, int entry) {
        IndexedImage picture = striped_picture();
        if (archive == PictureArchive::item && entry == 190)
            std::ranges::fill(picture.pixels, u8{0});
        return std::optional(picture);
    };
    expect(!cut_disc_fonts(one_blank, page), "a letter that is not there");
    expect(!cut_disc_fonts([](PictureArchive, int) { return IndexedImage{4, 4, std::vector<u8>(16, 1), {}}; }, page),
           "pictures too small");
}

void test_painted_map() {
    const RgbImage blank{12, 6, std::vector<u8>(std::size_t{12} * 6 * 3)};
    constexpr std::string_view positions =
        R"({"letters": [{"char": "a", "x": 1, "y": 1, "w": 4, "h": 3}, {"char": "b", "x": 10, "y": 4, "w": 4, "h": 3}]})";
    const GlyphMap glyphs = {{u'a', box(4, 3, 1, 2)}, {u'b', box(6, 6, 0, 6)}, {u'c', box(4, 3, 0, 1)}};
    const RgbImage map = paint_character_map(blank, positions, glyphs, nullptr);
    const auto read = read_character_map(map, positions, {u"ab", nullptr});
    expect(read && read->at(u'a').pixels == glyphs.at(u'a').pixels, "a painted letter reads back");
    expect(read && std::ranges::count(read->at(u'b').pixels, u8{232}) == 4, "a cell past the edge is cut off");
}
} // namespace

int main() {
    test_font();
    test_spacing_json();
    test_character_map();
    test_disc_pages();
    test_tim();
    test_pictures();
    test_letter_case();
    test_reader_refuses();
    test_labels();
    test_cells();
    test_hud();
    test_retranslation();
    test_disc_fonts();
    test_painted_map();
    if (failures == 0)
        std::puts("text: ok");
    return failures == 0 ? 0 : 1;
}
