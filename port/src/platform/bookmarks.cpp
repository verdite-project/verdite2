#include <kf/platform/bookmarks.h>

#include <cJSON.h>

#include <cmath>
#include <cstddef>
#include <memory>

namespace kf {
namespace {
struct JsonDeleter {
    void operator()(cJSON *json) const { cJSON_Delete(json); }
};
struct BookmarkField {
    const char *name;
    s32 Bookmark::*member;
    s32 largest; // either sign
};
constexpr s32 largest_place = 1 << 20; // past the 80-tile map's 163,840
constexpr s32 largest_angle = 4096;
constexpr std::array<BookmarkField, 6> fields = {{{"x", &Bookmark::x, largest_place},
                                                  {"y", &Bookmark::y, largest_place},
                                                  {"z", &Bookmark::z, largest_place},
                                                  {"pitch", &Bookmark::pitch, largest_angle},
                                                  {"yaw", &Bookmark::yaw, largest_angle},
                                                  {"roll", &Bookmark::roll, largest_angle}}};

std::optional<Bookmark> read_bookmark(const cJSON *slot) {
    Bookmark bookmark{};
    for (const auto &field : fields) {
        const cJSON *item = cJSON_GetObjectItemCaseSensitive(slot, field.name);
        if (!cJSON_IsNumber(item) || !(std::fabs(item->valuedouble) <= field.largest))
            return std::nullopt;
        bookmark.*field.member = static_cast<s32>(item->valuedouble);
    }
    return bookmark;
}
} // namespace

std::string bookmarks_text(const Bookmarks &bookmarks) {
    std::string text = "[";
    for (std::size_t slot = 0; slot < bookmarks.size(); ++slot) {
        text += slot ? ",\n " : "";
        const std::optional<Bookmark> &bookmark = bookmarks[slot];
        if (!bookmark) {
            text += "null";
            continue;
        }
        std::string body;
        for (const auto &field : fields)
            body += (body.empty() ? "\"" : ", \"") + std::string(field.name) +
                    "\": " + std::to_string((*bookmark).*field.member);
        text += "{" + body + "}";
    }
    return text + "]\n";
}

Bookmarks bookmarks_parse(const std::string &text) {
    Bookmarks bookmarks;
    const std::unique_ptr<cJSON, JsonDeleter> root(cJSON_Parse(text.c_str()));
    if (!cJSON_IsArray(root.get()))
        return bookmarks;
    const cJSON *slot = root->child;
    for (auto &bookmark : bookmarks) {
        if (!slot)
            break;
        bookmark = read_bookmark(slot);
        slot = slot->next;
    }
    return bookmarks;
}
} // namespace kf
