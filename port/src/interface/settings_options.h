#ifndef KF_INTERFACE_SETTINGS_OPTIONS_H
#define KF_INTERFACE_SETTINGS_OPTIONS_H

// What the settings window shows: main's settings window as an option table
// (verdite/options.h), its pages, order, labels and tooltips, over Settings. A
// row's id is its settings.json key. A new setting is a new row here. Reads and
// changes only through SettingsAccess, so it tests on its own.

#include <kf/platform/host.h>
#include <kf/platform/settings.h>

#include <verdite/options.h>

#include <functional>
#include <string>
#include <vector>

namespace kf {
struct SavedStateChoice {
    verdite::StatePlace place;
    std::string holds; // "area 2, level 1, HP 30/30, 5 min ago"
};

struct SettingsAccess {
    std::function<const Settings &()> now;
    std::function<void(const std::function<void(Settings &)> &)> change;
    std::function<void()> save_state; // to the chosen slot
    std::function<void(verdite::StatePlace)> load_state;
    std::vector<std::string> slots;        // what each slot holds, as the window opened
    std::vector<SavedStateChoice> earlier; // newest first
    std::function<void()> restore_fonts = nullptr;
    std::function<void()> rebuild_fonts = nullptr;
    std::function<void()> import_workbook = nullptr; // the Retranslation's
    std::function<void()> forget_workbook = nullptr;
    std::string newer_release = {}; // its tag, or "" when none is known
    std::function<void()> open_download_page = nullptr;
    std::vector<GamepadDevice> gamepads = {}; // plugged in as the window opened
};

[[nodiscard]] std::vector<verdite::OptionPage> settings_option_pages(SettingsAccess access);
} // namespace kf

#endif // KF_INTERFACE_SETTINGS_OPTIONS_H
