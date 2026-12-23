// Unit tests for the Retranslation's workbook: the zip (port/include/kf/platform/zip_entry.h), the
// spreadsheet (kf/text/spreadsheet.h) and what is taken from it (kf/text/workbook.h).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <kf/platform/zip_entry.h>
#include <kf/text/menu_text.h>
#include <kf/text/picture_text.h>
#include <kf/text/workbook.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

using namespace kf;
using namespace kf::text;

namespace {
// Two files, "mimetype" stored and "content.xml" deflated: "<a>", twenty times "words ", "</a>".
// clang-format off
const std::vector<u8> small_zip = {
    0x50, 0x4b, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x21, 0x00, 0x83, 0x16, 0xdc, 0x8c,
    0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x6d, 0x69, 0x6d, 0x65, 0x74, 0x79,
    0x70, 0x65, 0x78, 0x50, 0x4b, 0x03, 0x04, 0x14, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x21, 0x00, 0x64,
    0x9b, 0x82, 0xaf, 0x11, 0x00, 0x00, 0x00, 0x7f, 0x00, 0x00, 0x00, 0x0b, 0x00, 0x00, 0x00, 0x63, 0x6f, 0x6e,
    0x74, 0x65, 0x6e, 0x74, 0x2e, 0x78, 0x6d, 0x6c, 0xb3, 0x49, 0xb4, 0x2b, 0xcf, 0x2f, 0x4a, 0x29, 0x56, 0xa0,
    0x3f, 0x69, 0xa3, 0x9f, 0x68, 0x07, 0x00, 0x50, 0x4b, 0x01, 0x02, 0x14, 0x03, 0x14, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x21, 0x00, 0x83, 0x16, 0xdc, 0x8c, 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x08,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x01, 0x00, 0x00, 0x00, 0x00, 0x6d,
    0x69, 0x6d, 0x65, 0x74, 0x79, 0x70, 0x65, 0x50, 0x4b, 0x01, 0x02, 0x14, 0x03, 0x14, 0x00, 0x00, 0x00, 0x08,
    0x00, 0x00, 0x00, 0x21, 0x00, 0x64, 0x9b, 0x82, 0xaf, 0x11, 0x00, 0x00, 0x00, 0x7f, 0x00, 0x00, 0x00, 0x0b,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x01, 0x27, 0x00, 0x00, 0x00, 0x63,
    0x6f, 0x6e, 0x74, 0x65, 0x6e, 0x74, 0x2e, 0x78, 0x6d, 0x6c, 0x50, 0x4b, 0x05, 0x06, 0x00, 0x00, 0x00, 0x00,
    0x02, 0x00, 0x02, 0x00, 0x6f, 0x00, 0x00, 0x00, 0x61, 0x00, 0x00, 0x00, 0x00, 0x00};
// clang-format on

bool notes_say(const Workbook &workbook, std::string_view words) {
    return std::ranges::any_of(workbook.notes,
                               [&](const std::string &note) { return note.find(words) != std::string::npos; });
}
std::u16string words_of(const std::u16string *found) { return found ? *found : u"(none)"; }

constexpr u32 program_base = 0x80010000, chop_at = program_base + 0x100, quit_at = program_base + 0x140;
// A program with two of the US release's labels in it.
ProgramImage us_program() {
    std::vector<u8> file(0x1000);
    const auto put = [&file](std::size_t at, u32 value) {
        for (std::size_t i = 0; i < 4; ++i)
            file[at + i] = static_cast<u8>(value >> (8 * i));
    };
    std::ranges::copy(std::string_view("PS-X EXE"), file.begin());
    put(0x18, program_base);
    put(0x1C, 0x800);
    const auto label = [&file](u32 address, std::u16string_view words) {
        std::size_t at = address - program_base + 0x800;
        for (const char16_t letter : words)
            file[at++] = letter == u' ' ? menu_space_cell : menu_cell(letter).value_or(0);
        file[at] = 0xFF;
    };
    label(chop_at, u"  DAGGER ");
    label(quit_at, u"QUIT");
    return ProgramImage(std::move(file));
}
} // namespace

TEST_CASE("a file out of a zip") {
    CHECK(read_zip_entry(small_zip, "mimetype", 100) == "x");
    const auto content = read_zip_entry(small_zip, "content.xml", 1000).value_or("");
    CHECK(content.size() == 127);
    CHECK(content.starts_with("<a>words words "));
    CHECK_FALSE(read_zip_entry(small_zip, "content.xml", 126));
    CHECK_FALSE(read_zip_entry(small_zip, "content", 1000));
    CHECK_FALSE(read_zip_entry({}, "content.xml", 1000));
}

TEST_CASE("a damaged zip is no file, never a read past its end") {
    for (std::size_t size = 0; size < small_zip.size(); ++size) {
        const std::vector<u8> cut(small_zip.begin(), small_zip.begin() + static_cast<std::ptrdiff_t>(size));
        CHECK_FALSE(read_zip_entry(cut, "content.xml", 1000));
    }
    for (std::size_t at = 0; at < small_zip.size(); ++at)
        for (const int flip : {0x01, 0x80, 0xFF}) {
            std::vector<u8> bent = small_zip;
            bent[at] = static_cast<u8>(bent[at] ^ flip);
            const auto content = read_zip_entry(bent, "content.xml", 1000);
            CHECK((!content || content->size() == 127));
        }
}

TEST_CASE("a spreadsheet's cells as it shows them") {
    const auto sheets = read_sheets(R"(<?xml version="1.0"?><!-- <table:table table:name="no"> -->
<office:body><table:table table:name="One &amp; two" x='>'>
<table:table-row><table:table-cell><text:p>Key</text:p></table:table-cell><table:table-cell table:number-columns-repeated="2"/>
<table:table-cell><office:annotation><text:p>a comment</text:p></office:annotation><text:p>a<text:s text:c="3"/>b &lt;&#8217;&#x41;&no;</text:p><text:p>second<text:line-break/>third</text:p></table:table-cell>
<table:table-cell table:number-columns-repeated="16000"/></table:table-row>
<table:table-row table:number-rows-repeated="1000000"><table:table-cell table:number-columns-repeated="16384"/></table:table-row>
</table:table><table:table table:name="Empty"/></office:body>)");
    REQUIRE(sheets.size() == 2);
    CHECK(sheets[0].name == "One & two");
    REQUIRE(sheets[0].rows.size() == 1);
    CHECK(sheets[0].rows[0] == Sheet::Row{"Key", "", "", "a   b <\u2019A&no;\nsecond\nthird"});
    CHECK(sheets[1].rows.empty());
}

TEST_CASE("what is not a spreadsheet has no sheets, and a greedy one is cut short") {
    CHECK(read_sheets("").empty());
    CHECK(read_sheets("no tags").empty());
    CHECK(read_sheets("<table:table-row><table:table-cell><text:p>x</text:p></table:table-cell></table:table-row>")
              .empty());
    CHECK(read_sheets("<table:table table:name='a").empty());
    std::string greedy = "<table:table>";
    for (int i = 0; i < 3000; ++i)
        greedy +=
            "<table:table-row><table:table-cell table:number-columns-repeated='64'><text:p><text:s text:c='1000'/>x"
            "</text:p></table:table-cell></table:table-row>";
    const auto sheets = read_sheets(greedy);
    REQUIRE(sheets.size() == 1);
    CHECK(sheets[0].rows.size() < 2500);
}

TEST_CASE("the Mod EN column over the built-in words") {
    const std::vector<Sheet> sheets = {
        {"Messages",
         {{"Key", "Notes", " Mod EN "},
          {"T0", "", "\u201CHalt\u201D, he said. \n It\u2019s  shut.\r"},
          {"I545", "", "  "},
          {"T9999", "", "nobody"},
          {"X1", "", "nothing"},
          {"T1", "", "\u20AC5"}}},
        {"Menus & Names",
         {{"Kind", "US address", "Current US", "Mod EN"},
          {"Slot", "0x80010100", "", "Knife"},
          {"Slot", "0x80010140", "", "Leave"},
          {"Slot", "0x80010140", "", "Leave now"},
          {"Slot", "0x90000000", "", "Nowhere"},
          {"Slot", "0x80065764", "", "Left alone"},
          {"Code", "", "YES", "Aye"},
          {"Code", "", "NO", "Certainly not"}}},
        {"Messages in play", {{"Key", "Mod EN"}, {"H0", "You grew"}, {"H36", "one more"}, {"Hx", "?"}}}};
    const RetranslatedText built_in;
    const Workbook workbook = read_workbook(sheets, us_program());
    CHECK(words_of(workbook.text.picture(talk_archive, 0)) == u"\"Halt\", he said.\n It's  shut.");
    CHECK(words_of(workbook.text.picture(item_archive, 545)) == words_of(built_in.picture(item_archive, 545)));
    CHECK(words_of(workbook.text.label(u"DAGGER", LabelPlace::elsewhere)) == u"Knife");
    CHECK(words_of(workbook.text.label(u"QUIT", LabelPlace::window)) == u"Leave");
    CHECK(words_of(workbook.text.label(u"QUIT", LabelPlace::elsewhere)) == u"Quit");
    CHECK(words_of(workbook.text.label(u"YES", LabelPlace::elsewhere)) == u"Aye");
    CHECK(words_of(workbook.text.label(u"NO", LabelPlace::elsewhere)) == u"No");
    CHECK(workbook.text.messages()[0] == u"You grew");
    CHECK(workbook.text.differences_from(built_in) == 6);
    CHECK(notes_say(workbook, "I545: Mod EN is blank"));
    CHECK(notes_say(workbook, "T9999: the game has no such message"));
    CHECK(notes_say(workbook, "X1: the game has no such message"));
    CHECK(notes_say(workbook, "T1: \"\u20AC5\" has a character the fonts do not"));
    CHECK(notes_say(workbook, "0x80010140: the game has these words twice"));
    CHECK(notes_say(workbook, "0x90000000: the game has no such label"));
    CHECK(notes_say(workbook, "NO: \"Certainly not\" is over 11 letters"));
    CHECK(notes_say(workbook, "H36: the game has no such message"));
    CHECK(workbook.notes.size() == 8);
}

TEST_CASE("a workbook without the sheets changes nothing") {
    const Workbook workbook = read_workbook({}, ProgramImage({}));
    CHECK(workbook.text.differences_from(RetranslatedText{}) == 0);
    CHECK(workbook.notes.size() == 3);
}

TEST_CASE("the folder's workbook") {
    namespace fs = std::filesystem;
    const fs::path folder = fs::temp_directory_path() / ("kf2-workbook-" + std::to_string(std::random_device{}()));
    CHECK(find_workbook(folder).empty());
    fs::create_directories(folder);
    const auto touch = [&](const char *name) { std::ofstream(folder / name) << "x"; };
    touch("notes.txt");
    touch(".~lock.KF2_retranslation.ods#");
    touch("~retranslation.ods");
    CHECK(find_workbook(folder).empty());
    touch("a.ods");
    CHECK(find_workbook(folder).filename() == "a.ods");
    touch("KF2_ReTranslation.ods");
    CHECK(find_workbook(folder).filename() == "KF2_ReTranslation.ods");
    std::error_code error;
    fs::remove_all(folder, error);
}
