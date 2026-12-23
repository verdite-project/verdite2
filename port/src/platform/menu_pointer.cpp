#include <kf/platform/menu_pointer.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace kf {
namespace {
// Grown by slack on every side; the right and bottom edges are outside.
bool inside(MenuRect rect, MenuPoint at, int slack) {
    return at.x >= static_cast<float>(rect.x - slack) && at.x < static_cast<float>(rect.x + rect.width + slack) &&
           at.y >= static_cast<float>(rect.y - slack) && at.y < static_cast<float>(rect.y + rect.height + slack);
}

MenuRect around(MenuRect a, MenuRect b) {
    const int left = std::min(a.x, b.x), top = std::min(a.y, b.y);
    return {left, top, std::max(a.x + a.width, b.x + b.width) - left, std::max(a.y + a.height, b.y + b.height) - top};
}
} // namespace

void MenuPointer::move(std::optional<MenuPoint> at, std::uint64_t now_ns) {
    at_ = at;
    moved_at_ns_ = now_ns;
    has_cursor_ = true;
}

void MenuPointer::press(Button button, std::uint64_t now_ns) {
    if (!at_ || !active(now_ns))
        return;
    if (button == Button::right) {
        pressed_ = Press::back;
        return;
    }
    if (const auto row = row_at(*at_)) {
        pressed_ = Press::confirm;
        pressed_row_ = row;
    } else if (off_the_widget(*at_)) {
        pressed_ = Press::back;
    }
}

void MenuPointer::scroll(float notches) {
    if (std::isfinite(notches))
        notches_ = std::clamp(notches_ + notches, -64.0f, 64.0f);
}

void MenuPointer::begin_frame() { drawing_ = {}; }

void MenuPointer::begin_widget() {
    drawing_ = {};
    drawing_.present = true;
}

void MenuPointer::add_row(int row, MenuRect rect) { drawing_.rows.push_back({row, rect}); }

void MenuPointer::add_area(MenuRect rect) { drawing_.areas.push_back(rect); }

void MenuPointer::frame_shown(std::uint64_t now_ns) {
    if (drawing_.present && !active(now_ns)) {
        // A menu has just opened: nothing the mouse did before was meant for it.
        has_cursor_ = false;
        pressed_ = Press::none;
        pressed_row_.reset();
        notches_ = 0;
    }
    shown_ = std::exchange(drawing_, {});
    shown_at_ns_ = now_ns;
}

bool MenuPointer::active(std::uint64_t now_ns) const { return shown_.present && now_ns - shown_at_ns_ < stale_ns; }

bool MenuPointer::on_a_row(std::uint64_t now_ns) const { return active(now_ns) && at_ && row_at(*at_).has_value(); }

MenuPointer::Read MenuPointer::read(Pad pad, std::uint64_t now_ns) {
    Read asked;
    const float whole = std::trunc(notches_);
    notches_ -= whole; // a widget with nothing to scroll spends it too
    const Press pressed = std::exchange(pressed_, Press::none);
    const std::optional<int> pressed_row = std::exchange(pressed_row_, std::nullopt);
    if (pad == Pad::moved)
        has_cursor_ = false;
    if (pad == Pad::idle && active(now_ns)) {
        asked.press = pressed;
        if (pressed == Press::none) // a click is on the row that was there
            asked.scroll = static_cast<int>(whole);
        if (pressed == Press::confirm)
            asked.row = pressed_row;
        else if (pressed == Press::none && has_cursor_ && at_ && now_ns - moved_at_ns_ < idle_ns)
            asked.row = row_at(*at_);
    }
    if (pad == Pad::answered || asked.press != Press::none) {
        shown_.rows.clear();
        shown_.areas.clear();
    }
    return asked;
}

std::optional<int> MenuPointer::row_at(MenuPoint at) const {
    const auto hit = std::ranges::find_if(shown_.rows, [at](const Row &row) { return inside(row.rect, at, 0); });
    return hit == shown_.rows.end() ? std::nullopt : std::optional(hit->row);
}

bool MenuPointer::off_the_widget(MenuPoint at) const {
    std::optional<MenuRect> bounds;
    const auto include = [&bounds](MenuRect rect) { bounds = bounds ? around(*bounds, rect) : rect; };
    for (const Row &row : shown_.rows)
        include(row.rect);
    for (const MenuRect &area : shown_.areas)
        include(area);
    return bounds && !inside(*bounds, at, edge_slack_px);
}
} // namespace kf
