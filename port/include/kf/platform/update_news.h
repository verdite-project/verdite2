#ifndef KF_PLATFORM_UPDATE_NEWS_H
#define KF_PLATFORM_UPDATE_NEWS_H

// What is known of newer releases: reading GitHub's answer and the notes kept
// of it, and deciding what to tell the player. No network, clock or files, so
// it tests on its own. The check itself is update_check.h's.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace kf {
struct Release {
    std::string tag;  // "v0.9.0"
    std::string page; // its download page, on github.com
    bool operator==(const Release &) const = default;
};

// update.json, a cache anyone can edit: what is missing or of another type
// reads as absent.
struct UpdateNotes {
    std::optional<std::int64_t> checked_s; // when GitHub last answered, in Unix seconds
    std::optional<Release> latest;
    std::string skipped; // the tag the player wants to hear no more of
};
[[nodiscard]] UpdateNotes read_update_notes(const std::string &json);

// The release in the answer of GitHub's releases/latest.
[[nodiscard]] std::optional<Release> release_in_answer(const std::string &json);

// Once an hour; a last time in the future is a clock that was wrong.
[[nodiscard]] bool update_check_due(const UpdateNotes &notes, std::int64_t now_s);

// The latest release if it is above version (MAJOR.MINOR.PATCH, what follows is
// ignored, as in a tag) and was not skipped.
[[nodiscard]] std::optional<Release> release_to_announce(const UpdateNotes &notes, std::string_view version);

// False for a build from no release (0.0.0): it has nothing to compare.
[[nodiscard]] bool is_a_release(std::string_view version);
} // namespace kf

#endif // KF_PLATFORM_UPDATE_NEWS_H
