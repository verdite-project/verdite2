// Unit tests for the debug tools' bookmarks file and item names
// (port/include/kf/platform/bookmarks.h, item_names.h).
#include <kf/platform/bookmarks.h>
#include <kf/platform/item_names.h>

#include <array>
#include <cstdio>

using namespace kf;

namespace {
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

void bookmarks_round_trip() {
    Bookmarks bookmarks;
    bookmarks[1] = Bookmark{70000, -12800, 90000, -100, 2500, 0};
    const Bookmarks read = bookmarks_parse(bookmarks_text(bookmarks));
    expect(!read[0] && !read[2] && !read[3], "empty slots stay empty");
    const Bookmark back = read[1].value_or(Bookmark{});
    expect(back.x == 70000 && back.y == -12800 && back.z == 90000 && back.pitch == -100 && back.yaw == 2500 &&
               back.roll == 0,
           "a bookmark comes back whole");
}

void bad_bookmarks_are_empty() {
    expect(!bookmarks_parse("")[0] && !bookmarks_parse("{}")[0], "no file, or not a list");
    const Bookmarks read = bookmarks_parse(R"([{"x": 1, "y": 2}, {"x": 9e99, "y": 0, "z": 0, "pitch": 0, "yaw": 0, "roll": 0},
        {"x": "1", "y": 0, "z": 0, "pitch": 0, "yaw": 0, "roll": 0}, 5, {}, {}])");
    expect(!read[0] && !read[1] && !read[2] && !read[3], "a missing, huge or mistyped field: an empty slot");
}

void names() {
    constexpr std::array<unsigned char, 6> elfs = {4, 11, 5, 0x32, 18, 0xFF};
    expect(item_name(elfs) == "ELF'S", "letters and the apostrophe");
    constexpr std::array<unsigned char, 3> spaced = {0, 0x7F, 1};
    expect(item_name(spaced) == "A B", "a full row needs no end");
    constexpr std::array<unsigned char, 2> placeholder = {0, 0xFF};
    expect(item_name(placeholder).empty(), "the placeholder is no name");
}

void categories() {
    const std::array<std::string, 6> table = {"DAGGER", "SWORD", "", "", "HELM", "CAP"};
    const auto found = item_categories(table);
    expect(found.size() == 2 && found[0].first == 0 && found[0].last == 1 && found[1].first == 4 && found[1].last == 5,
           "a category is a run of names");
    expect(found[0].label == "Items 0 to 1", "an unknown table is named by ids");
}
} // namespace

int main() {
    bookmarks_round_trip();
    bad_bookmarks_are_empty();
    names();
    categories();
    if (failures == 0)
        std::printf("debug data: all passed\n");
    return failures == 0 ? 0 : 1;
}
