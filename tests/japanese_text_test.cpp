// Unit tests for the Japanese disc's text (port/include/kf/text/japanese_*.h):
// reading a program's constants, its song files, the letters and the archives.
// Everything here is made up; nothing of a disc is in it.
#include "../port/src/text/japanese_layer.h"

#include <kf/text/hud_text.h>
#include <kf/text/japanese_font.h>
#include <kf/text/japanese_menu.h>
#include <kf/text/japanese_script.h>
#include <kf/text/japanese_words.h>
#include <kf/text/menu_text.h>
#include <kf/text/program_reader.h>
#include <kf/text/song_file.h>

#include <algorithm>
#include <cstdio>
#include <string_view>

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

void put_half(std::span<u8> bytes, std::size_t at, std::size_t value) {
    bytes[at] = static_cast<u8>(value);
    bytes[at + 1] = static_cast<u8>(value >> 8);
}
void put_long(std::span<u8> bytes, std::size_t at, u32 value) {
    put_half(bytes, at, value & 0xFFFF);
    put_half(bytes, at + 2, value >> 16);
}

// ---- the program reader ----

constexpr u32 text_address = 0x80010000;
constexpr int zero = 0, v0 = 2, a0 = 4, a1 = 5, sp = 29, ra = 31;
constexpr u32 nop = 0;

constexpr u32 immediate(u32 op, int rt, int rs, u32 value) {
    return (op << 26) | (static_cast<u32>(rs) << 21) | (static_cast<u32>(rt) << 16) | (value & 0xFFFF);
}
constexpr u32 addiu(int rt, int rs, int value) { return immediate(9, rt, rs, static_cast<u32>(value)); }
constexpr u32 lui(int rt, u32 value) { return immediate(15, rt, 0, value); }
constexpr u32 sh(int rt, int at, int base) { return immediate(41, rt, base, static_cast<u32>(at)); }
constexpr u32 lhu(int rt, int at, int base) { return immediate(37, rt, base, static_cast<u32>(at)); }
constexpr u32 lw(int rt, int at, int base) { return immediate(35, rt, base, static_cast<u32>(at)); }
constexpr u32 bne(int rs, int rt, int words) { return immediate(5, rt, rs, static_cast<u32>(words)); }
constexpr u32 jal(u32 target) { return (3U << 26) | ((target >> 2) & 0x03FFFFFF); }
constexpr u32 jump(u32 target) { return (2U << 26) | ((target >> 2) & 0x03FFFFFF); }
constexpr u32 return_jump = (static_cast<u32>(ra) << 21) | 8;

ProgramImage program(std::span<const u32> words) {
    std::vector<u8> file(0x800 + (4 * words.size()));
    put_long(file, 0x18, text_address);
    for (std::size_t i = 0; i < words.size(); ++i)
        put_long(file, 0x800 + (4 * i), words[i]);
    return ProgramImage(std::move(file));
}
bool any_call(const ProgramCall &) { return true; }

void test_program_image() {
    const ProgramImage image = program(std::array{0x04030201U});
    expect(image.word_at(text_address) == 0x04030201U && image.byte_at(text_address + 3) == 4, "a program's bytes");
    expect(!image.word_at(text_address + 1) && !image.byte_at(0) && !image.byte_at(0xFFFFFFFF), "none outside it");
    expect(!ProgramImage({}).byte_at(0) && !ProgramImage(std::vector<u8>(100)).byte_at(0), "a file cut short");
}

void test_walk() {
    // A label built on the stack, its address handed over in the delay slot.
    const ProgramImage label = program(std::array{addiu(sp, sp, -32), addiu(v0, zero, 7), sh(v0, 16, sp),
                                                  jal(0x80020000), addiu(a1, sp, 16), nop});
    const auto state = walk_to_call(label, {text_address}, any_call);
    const auto at = state ? state->get(Register::a1) : std::nullopt;
    expect(at && state->half_at(*at) == u16{7}, "what a call is given, its delay slot done");
    expect(!walk_to_call(label, {text_address}, [](const ProgramCall &) { return false; }), "no call wanted");
    expect(routine_of(label, text_address + 12) == text_address, "the routine of an address");
    expect(!routine_of(label, 0x90000000), "an address in none");

    // Its argument chooses, as the program would branch.
    const ProgramImage choice = program(std::array{bne(a0, zero, 3), addiu(v0, zero, 1), jump(text_address + 20), nop,
                                                   addiu(v0, zero, 2), return_jump, nop});
    const auto chosen = [&choice](u32 argument) {
        const auto end = walk_to_return(choice, {text_address, WalkPath::followed, {{Register::a0, argument}}});
        return end ? end->get(Register::v0) : std::nullopt;
    };
    expect(chosen(0) == 1U && chosen(5) == 2U, "a branch on a known value");

    const ProgramImage unknown = program(std::array{lui(v0, 0x1000), lw(a1, 0, v0), addiu(a1, a1, 1),
                                                    lui(a0, 0x8001), lhu(a0, 0, a0), jal(0x80020000), nop});
    const auto known = walk_to_call(unknown, {text_address}, any_call);
    expect(known && !known->get(Register::a1), "nothing is made up for memory outside the program");
    expect(known && known->get(Register::a0) == 0x1000U, "and its own is read");
}

void test_endless_programs() {
    const ProgramImage loop = program(std::array{jump(text_address), nop});
    expect(!walk_to_return(loop, {text_address, WalkPath::followed}), "a loop is given up");
    expect(!walk_to_return(program(std::array{nop}), {text_address, WalkPath::followed}), "running off the end");
    std::vector<u32> noise(4096);
    u32 random = 1;
    for (u32 &word : noise)
        word = random = (random * 1664525) + 1013904223;
    const ProgramImage image = program(noise);
    for (u32 at = 0; at < 4096 * 4; at += 64) {
        (void)walk_to_return(image, {text_address + at, WalkPath::followed});
        (void)walk_to_call(image, {text_address + at}, [](const ProgramCall &call) { return call.target == 1; });
    }
    expect(true, "any words at all come to an end");
}

void test_unknown_programs() {
    const auto read = JapaneseScript::read(std::vector<u8>(4096), {});
    expect(std::holds_alternative<std::string>(read), "a program the tables are not for is refused");
}

// ---- the songs ----

constexpr std::size_t bank_bytes = 32 + (128 * 16) + 512 + 512; // one program

std::vector<u8> song_file() {
    std::vector<u8> file(bank_bytes + 16);
    std::ranges::copy(std::string_view("pBAV"), file.begin());
    put_half(file, 0x12, 1);                            // programs
    put_half(file, 0x16, 1);                            // samples
    put_half(file, bank_bytes - 512 + 2, 2);            // the first one's size, in eights
    for (const std::string_view sequence : {"pQES0000", "pQES1111"})
        file.insert(file.end(), sequence.begin(), sequence.end());
    return file;
}

void test_songs() {
    const std::vector<u8> file = song_file();
    const auto second = song_layout(file, 1);
    expect(second && second->bank_at == 0 && second->samples_at == bank_bytes &&
               second->sequence_at == bank_bytes + 16 + 8,
           "the second song and its bank");
    expect(!song_layout(file, 2) && !song_layout({}, 0), "a song that is not there");

    std::vector<u8> pictured(32);
    put_long(pictured, 0, 0x10); // a TIM with only pixels, of 24 bytes
    put_long(pictured, 8, 24);
    pictured.insert(pictured.end(), file.begin(), file.end());
    const auto after = song_layout(pictured, 0);
    expect(after && after->bank_at == 32, "past the pictures in front");
    put_long(pictured, 8, 0);
    expect(!song_layout(pictured, 0), "a picture of no size");
    put_long(pictured, 8, 0xFFFFFFFF);
    expect(!song_layout(pictured, 0), "a picture past the file's end");

    for (std::size_t bytes = 0; bytes < bank_bytes + 16; bytes += 13)
        expect(!song_layout(std::span(file).first(bytes), 0), "a file cut short");
    std::vector<u8> broken = file;
    put_half(broken, 0x12, 0xFFFF);
    expect(!song_layout(broken, 0), "more programs than a bank has");
    broken = file;
    put_half(broken, bank_bytes - 512 + 2, 0xFFFF);
    expect(!song_layout(broken, 0), "samples past the file's end");
}

// ---- the letters ----

void test_codes() {
    const auto codes = japanese_codes(u"アガパA");
    expect(codes == JapaneseCodes({0x00, 0x05 | voiced_mark, 0x19 | half_voiced_mark, latin_character | u'A'}),
           "a kana, its accents over the plain one, and Latin");
    expect(!japanese_codes(u"鬱"), "a character the font lacks");
    expect(latin_of(latin_character | u'x') == u'x' && latin_of(0xE0) == u'N' && !latin_of(0x00), "Latin cells");
}

IndexedImage blank_page() {
    IndexedImage page{256, 256, std::vector<u8>(std::size_t{256} * 256)};
    page.palette[1] = 0x7FFF;
    return page;
}

void test_letter_cells() {
    IndexedImage us_page = blank_page(), japanese_page = blank_page();
    us_page.at(130, 2) = 1;     // in the way of the first cell right of the letters
    japanese_page.at(16, 1) = 1; // cell 1's
    JapaneseLetters letters(us_page, japanese_page);
    const auto first = letters.letter(1, 100);
    expect(first.written && !letters.letter(1, 101).written, "a letter is written once");
    expect(letters.letter(1, 101).at.x == first.at.x, "and stays where it is");
    expect(first.at.x >= 144 || first.at.y >= 105, "clear of the US letters and of what is in the page");
    expect(letters.pixels(1).at(1, 1) == 1, "its pixels, in the US palette");
    const IndexedImage none = letters.pixels(5000);
    expect(std::ranges::all_of(none.pixels, [](u8 pixel) { return pixel == 0; }), "a cell past the page is blank");

    const int count = static_cast<int>(letters.cell_count());
    for (int cell = 2; cell <= count; ++cell)
        expect(letters.letter(cell, 200).written, "every cell is used before one is used again");
    expect(letters.letter(count + 1, 300).at.x == first.at.x && letters.letter(1, 301).written,
           "then the one drawn longest ago");
    letters.forget();
    expect(letters.letter(count, 400).written, "a page written over has no letters");

    JapaneseLetters full({8, 8, std::vector<u8>(64)}, japanese_page);
    expect(full.cell_count() == 0 && !full.letter(1, 0).written, "a page with no room");
}

void test_layout() {
    const auto kana = lay_japanese({0x00, 0x05 | voiced_mark}, {});
    expect(kana.size() == 3 && kana[1].x == japanese_advance && kana[2].x == japanese_advance &&
               kana[2].cell == voiced_cell,
           "a cell every advance, the accent over its kana");
    const auto mixed = lay_japanese({latin_character | u'a', 0x00}, {});
    expect(mixed.size() == 2 && mixed[0].source == LetterSource::us_font && mixed[0].cell == menu_cell(u'A') &&
               mixed[1].x == menu_advance + 1,
           "Latin in the disc's capitals, closer together");
    const auto right = lay_japanese({blank_cell, blank_cell, latin_character | u'A'}, {});
    expect(right.size() == 1 && right[0].x == (3 * japanese_advance) - menu_advance, "aligned right by its blanks");
    expect(lay_japanese({}, {}).empty(), "nothing");
}

void test_words() {
    expect(japanese_words(u"DISPLAY 1/6") == u"ディスプレイ 1/6", "a word, and a number as it is");
    expect(japanese_words(u"DOWNSAMPLE CRT") == u"ダウンサンプル CRT", "phrase by phrase");
    expect(japanese_words(u"ON") == u"On" && !japanese_words(u"ONE") && !japanese_words(u""), "whole words only");
}

// ---- the archives ----

constexpr u32 tim_id = 0x10;

// An archive of one-sector entries, each beginning with a word and filled with a byte.
struct Content {
    u32 id;
    u8 fill;
};
std::vector<u8> archive(std::span<const Content> entries) {
    std::vector<u8> bytes(disc_sector_bytes * (entries.size() + 1));
    put_half(bytes, 0, entries.size());
    for (std::size_t i = 0; i <= entries.size(); ++i)
        put_half(bytes, 2 + (2 * i), i + 1);
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const std::span<u8> entry = std::span(bytes).subspan((i + 1) * disc_sector_bytes, disc_sector_bytes);
        std::ranges::fill(entry, entries[i].fill);
        put_long(entry, 0, entries[i].id);
        write_checksum(entry);
    }
    return bytes;
}

void test_archives() {
    const std::vector<u8> us = archive(std::array<Content, 3>{{{tim_id, 1}, {0x41, 1}, {tim_id, 1}}});
    std::vector<u8> japanese = archive(std::array<Content, 3>{{{tim_id, 2}, {0x41, 2}, {tim_id, 2}}});
    japanese[(3 * disc_sector_bytes) + 100] ^= 1; // the third no longer adds up
    const auto mixed = with_japanese_pictures(us, japanese);
    expect(mixed && (*mixed)[disc_sector_bytes + 100] == 2, "a picture is the Japanese one");
    expect(mixed && (*mixed)[(2 * disc_sector_bytes) + 100] == 1, "a model is not");
    expect(mixed && (*mixed)[(3 * disc_sector_bytes) + 100] == 1, "nor a picture with a bad checksum");
    expect(!with_japanese_pictures(us, archive(std::array<Content, 2>{{{tim_id, 2}, {tim_id, 2}}})),
           "archives with other tables are not mixed");
    expect(!with_japanese_pictures(us, {}) && !with_japanese_pictures({}, japanese), "an archive that is not there");
    const auto cut = with_japanese_pictures(us, std::span(japanese).first(disc_sector_bytes + 10));
    expect(cut == us, "entries past the archive's end are left");
    expect(!with_japanese_messages(us, japanese), "an archive with no message page");

    std::array<u8, 16> entry{1, 2, 3};
    write_checksum(entry);
    expect(has_good_checksum(entry), "a checksum written is good");
    entry[0] ^= 1;
    expect(!has_good_checksum(entry) && !has_good_checksum({}), "and tells a change");
}
} // namespace

int main() {
    test_program_image();
    test_walk();
    test_endless_programs();
    test_unknown_programs();
    test_songs();
    test_codes();
    test_letter_cells();
    test_layout();
    test_words();
    test_archives();
    if (failures == 0)
        std::puts("japanese text: ok");
    return failures == 0 ? 0 : 1;
}
