// The settings page's C face for GAME (kf/platform/settings_page.h) over the
// rows and pages in settings_rows.h.
#include <kf/platform/interface.h>
#include <kf/platform/settings_page.h>
#include <kf/platform/settings_rows.h>

#include <algorithm>
#include <cstdio>
#include <span>
#include <string_view>

namespace kf {
namespace {
static_assert(KF_SETTINGS_ROWS == settings_page_rows);
static_assert(KF_SETTINGS_TEXT > settings_label_chars && KF_SETTINGS_TEXT > settings_value_chars);

SettingsPages &pages() {
    static SettingsPages shown(settings_rows());
    return shown;
}

void copy_text(std::span<char> to, std::string_view text) {
    const std::size_t length = std::min(text.size(), to.size() - 1);
    std::copy_n(text.begin(), length, to.begin());
    to[length] = '\0';
}
} // namespace
} // namespace kf

extern "C" void kf_settings_page_open(void) { kf::pages().open(); }

extern "C" void kf_settings_page_view(KfSettingsPageView *view) {
    const kf::SettingsPages &pages = kf::pages();
    const kf::Settings &now = kf::settings();
    *view = {};
    kf::copy_text(view->title, pages.title());
    view->selected = static_cast<int>(pages.selected());
    const auto rows = pages.rows();
    view->row_count = static_cast<int>(std::min(rows.size(), kf::settings_page_rows));
    for (std::size_t i = 0; i < static_cast<std::size_t>(view->row_count); ++i) {
        const kf::SettingsRow &row = *rows[i];
        kf::copy_text(view->rows[i].label, row.label);
        if (row.window) {
            view->rows[i].usable = 1;
            continue;
        }
        kf::copy_text(view->rows[i].value, row.text(row.get(now)).substr(0, kf::settings_value_chars));
        view->rows[i].usable = !row.usable || row.usable(now) ? 1 : 0;
    }
}

extern "C" void kf_settings_page_move_row(int delta) { kf::pages().move_row(delta); }

extern "C" void kf_settings_page_move_topic(int delta) { kf::pages().move_topic(delta); }

extern "C" void kf_settings_page_select_row(int row) {
    if (row >= 0)
        kf::pages().select_row(static_cast<std::size_t>(row));
}

extern "C" int kf_settings_page_step(int direction) {
    return kf::pages().step(direction < 0 ? kf::StepDirection::back : kf::StepDirection::forward) ? 1 : 0;
}

extern "C" int kf_settings_page_open_row(void) {
    const kf::SettingsPages &pages = kf::pages();
    const char *window = pages.rows()[pages.selected()]->window;
    if (!window)
        return 0;
    kf::settings_put_back();
    return kf::interface_open(window) ? 1 : 0;
}

extern "C" int kf_settings_page_changed(void) { return kf::settings_unsaved() ? 1 : 0; }

extern "C" void kf_settings_page_save(void) {
    if (const auto problem = kf::settings_keep())
        std::fprintf(stderr, "kf2: the settings were not saved: %s\n", problem->c_str());
}

extern "C" void kf_settings_page_discard(void) { kf::settings_put_back(); }
