#include <kf/platform/update_news.h>

#include <cJSON.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <memory>

namespace kf {
namespace {
struct JsonDeleter {
    void operator()(cJSON *json) const { cJSON_Delete(json); }
};
using Json = std::unique_ptr<cJSON, JsonDeleter>;

Json parsed(const std::string &text) { return Json(cJSON_ParseWithLength(text.c_str(), text.size())); }

std::string text_in(const cJSON *object, const char *key) {
    const char *text = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(object, key));
    return text ? text : "";
}

// Both are shown to the player, and the page is handed to the desktop to open:
// nothing but a plain tag and an address on GitHub gets through.
std::optional<Release> checked_release(Release release) {
    constexpr std::size_t longest_tag = 40, longest_page = 300;
    const auto plain = [](char c) { return c > ' ' && c < 0x7F && c != '"' && c != '\\' && c != '\''; };
    const bool good = !release.tag.empty() && release.tag.size() <= longest_tag &&
                      release.page.size() <= longest_page && release.page.starts_with("https://github.com/") &&
                      std::ranges::all_of(release.tag, plain) && std::ranges::all_of(release.page, plain);
    return good ? std::optional(std::move(release)) : std::nullopt;
}

using Version = std::array<int, 3>;

std::optional<Version> version_in(std::string_view text) {
    if (text.starts_with('v') || text.starts_with('V'))
        text.remove_prefix(1);
    Version version{};
    for (std::size_t part = 0; part < version.size(); ++part) {
        if (part > 0) {
            if (!text.starts_with('.'))
                return part == 1 ? std::nullopt : std::optional(version); // v1 is no version, v1.2 is
            text.remove_prefix(1);
        }
        const auto read = std::from_chars(text.data(), text.data() + text.size(), version[part]);
        if (read.ec != std::errc() || version[part] < 0)
            return std::nullopt;
        text.remove_prefix(static_cast<std::size_t>(read.ptr - text.data()));
    }
    return version;
}
} // namespace

UpdateNotes read_update_notes(const std::string &json) {
    const Json root = parsed(json);
    UpdateNotes notes;
    if (const cJSON *checked = cJSON_GetObjectItemCaseSensitive(root.get(), "checked"); cJSON_IsNumber(checked)) {
        constexpr double latest_s = 1e12;
        if (std::abs(checked->valuedouble) < latest_s)
            notes.checked_s = static_cast<std::int64_t>(checked->valuedouble);
    }
    notes.latest = checked_release({text_in(root.get(), "tag"), text_in(root.get(), "page")});
    notes.skipped = text_in(root.get(), "skipped");
    return notes;
}

std::optional<Release> release_in_answer(const std::string &json) {
    const Json root = parsed(json);
    return checked_release({text_in(root.get(), "tag_name"), text_in(root.get(), "html_url")});
}

bool update_check_due(const UpdateNotes &notes, std::int64_t now_s) {
    constexpr std::int64_t between_s = 3600;
    return !notes.checked_s || *notes.checked_s > now_s || now_s - *notes.checked_s >= between_s;
}

std::optional<Release> release_to_announce(const UpdateNotes &notes, std::string_view version) {
    if (!notes.latest || notes.latest->tag == notes.skipped)
        return std::nullopt;
    const auto latest = version_in(notes.latest->tag), running = version_in(version);
    return latest && running && *latest > *running ? notes.latest : std::nullopt;
}

bool is_a_release(std::string_view version) {
    const auto running = version_in(version);
    return running && *running != Version{};
}
} // namespace kf
