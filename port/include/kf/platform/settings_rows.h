#ifndef KF_PLATFORM_SETTINGS_ROWS_H
#define KF_PLATFORM_SETTINGS_ROWS_H

// The rows of the settings page in the game's menu, as a table: what a player
// would choose for their hardware or their taste, not every option there is
// (settings.json has those). A new row is an entry in settings_rows.cpp; a
// page with no rows is not shown.
//
// A row reads and sets the options themselves, so one row can stand for
// several, as Verdite2's combined rows do; what the file's keys are is
// settings.cpp's business. Knows nothing of drawing. Game thread.

#include <kf/platform/settings.h>

#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace kf {
// In the order the menu turns through them.
enum class SettingsTopic : u8 { display, graphics, world, gameplay, controls, sound, count };

struct SettingsRow {
    SettingsTopic topic;
    const char *label;             // up to settings_label_chars of the menu font
    std::span<const double> steps; // what Left and Right go through, ascending
    // A value in the menu font, up to settings_value_chars. A value off the
    // steps (set by hand in the file) is shown as it is.
    std::string (*text)(double value);
    double (*get)(const Settings &settings);
    void (*set)(Settings &settings, double value);
    bool (*usable)(const Settings &settings) = nullptr; // false: drawn dark, steps refused; null: always
    // Instead of a value (no steps, text, get or set): the interface's window it opens (kf/platform/interface.h).
    const char *window = nullptr;
};
inline constexpr std::size_t settings_label_chars = 16; // what the row's box holds
inline constexpr std::size_t settings_value_chars = 18; // from the value column to the frame's edge
inline constexpr std::size_t settings_page_rows = 7;    // what the screen holds under the header

std::span<const SettingsRow> settings_rows();

enum class StepDirection : signed char { back = -1, forward = 1 };
// The step before or after value, round the ends. A value off the steps goes
// to the nearest one on that side.
double settings_next_step(const SettingsRow &row, double value, StepDirection direction);

// The page's state without its drawing: which topic and row are shown, and
// what a step does. A step is tried live (settings_try); keeping or putting
// back what was tried is settings.h's.
class SettingsPages {
public:
    // The rows are borrowed and must outlive this.
    explicit SettingsPages(std::span<const SettingsRow> rows);

    void open(); // the topic last shown, its first row
    void move_row(int delta);   // wraps
    void move_topic(int delta); // wraps, to its first row
    void select_row(std::size_t row);
    bool step(StepDirection direction); // the selected row; false when it cannot change now

    std::string title() const; // "DISPLAY 1/4"
    std::size_t selected() const { return row_; }
    std::span<const SettingsRow *const> rows() const; // the topic's

private:
    struct Page {
        SettingsTopic topic;
        std::vector<const SettingsRow *> rows;
    };
    std::vector<Page> pages_; // those with rows
    std::size_t page_ = 0, row_ = 0;
};
} // namespace kf

#endif // KF_PLATFORM_SETTINGS_ROWS_H
