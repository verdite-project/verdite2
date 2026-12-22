#ifndef KF_PLATFORM_SETTINGS_FILE_H
#define KF_PLATFORM_SETTINGS_FILE_H

// Writing settings.json without disturbing it: an edit names one option by its
// dotted path and touches nothing else, so keys this build does not know, and
// what a player wrote by hand, stay as they are (the file is laid out again,
// with its keys in the same order). Knows no option.

#include <optional>
#include <span>
#include <string>

namespace kf {
struct SettingEdit {
    std::string key;                 // dotted path: "display.aspect"
    std::optional<std::string> json; // the value as JSON text; none removes the key
};

// text with the edits made. Groups an edit needs are created, and one that a
// removal leaves empty goes too. Empty when text is not a JSON object or an
// edit's value is not JSON.
[[nodiscard]] std::optional<std::string> settings_text_edited(const std::string &text,
                                                              std::span<const SettingEdit> edits);

// Makes the edits in the file at path, read again now: a temporary file beside
// it, then a rename over it, so a crash leaves the old file or the new one. A
// missing file is an empty one. One that is not a JSON object is kept as
// path.broken and a new one started. Returns what went wrong, or nothing.
[[nodiscard]] std::optional<std::string> settings_file_edit(const std::string &path,
                                                            std::span<const SettingEdit> edits);
} // namespace kf

#endif // KF_PLATFORM_SETTINGS_FILE_H
