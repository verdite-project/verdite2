// Unit tests for the menu pointer (port/include/kf/platform/menu_pointer.h).
#include <kf/platform/menu_pointer.h>

#include <cmath>
#include <cstdio>

using kf::MenuPoint;
using kf::MenuPointer;
using Button = MenuPointer::Button;
using Pad = MenuPointer::Pad;
using Press = MenuPointer::Press;

namespace {
int failures = 0;
constexpr std::uint64_t ms = 1'000'000;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

// Three boxes as the system menu has them: 124x24, 26 apart, with a 2 px gutter.
void show_menu(MenuPointer &pointer, std::uint64_t now) {
    pointer.begin_frame();
    pointer.begin_widget();
    for (int row = 0; row < 3; ++row)
        pointer.add_row(row, {25, 39 + 26 * row, 124, 24});
    pointer.frame_shown(now);
}
constexpr MenuPoint on_row_0 = {60, 50}, on_row_1 = {60, 76}, on_row_2 = {60, 100};
constexpr MenuPoint in_the_gutter = {60, 64}, well_off = {250, 76}, just_off = {152, 76};

void hover_moves_the_cursor() {
    MenuPointer pointer;
    show_menu(pointer, 0);
    expect(!pointer.read(Pad::idle, 1).row, "a mouse that has not moved has no row");
    pointer.move(on_row_1, 10 * ms);
    expect(pointer.read(Pad::idle, 11 * ms).row == 1, "the row under it");
    pointer.move(in_the_gutter, 12 * ms);
    expect(!pointer.read(Pad::idle, 13 * ms).row, "between two rows: none");
    pointer.move(std::nullopt, 14 * ms);
    expect(!pointer.read(Pad::idle, 15 * ms).row, "off the picture: none");
}

void whichever_moved_last() {
    MenuPointer pointer;
    show_menu(pointer, 0);
    pointer.move(on_row_1, 1 * ms);
    expect(!pointer.read(Pad::moved, 2 * ms).row, "the pad's move wins");
    show_menu(pointer, 100 * ms);
    expect(!pointer.read(Pad::idle, 101 * ms).row, "and keeps the cursor");
    pointer.move(on_row_2, 102 * ms);
    expect(pointer.read(Pad::idle, 103 * ms).row == 2, "until the mouse moves");
    show_menu(pointer, 2200 * ms);
    show_menu(pointer, 2201 * ms);
    expect(!pointer.read(Pad::idle, 2202 * ms).row, "a mouse left alone lets go");
}

void clicks() {
    MenuPointer pointer;
    show_menu(pointer, 0);
    pointer.move(on_row_2, 1 * ms);
    pointer.press(Button::left, 2 * ms);
    auto read = pointer.read(Pad::idle, 3 * ms);
    expect(read.press == Press::confirm && read.row == 2, "a click confirms its row");
    expect(pointer.read(Pad::idle, 4 * ms).press == Press::none, "once");

    show_menu(pointer, 10 * ms);
    pointer.move(in_the_gutter, 11 * ms);
    pointer.press(Button::left, 12 * ms);
    expect(pointer.read(Pad::idle, 13 * ms).press == Press::none, "between rows: nothing");
    pointer.move(just_off, 14 * ms);
    pointer.press(Button::left, 15 * ms);
    expect(pointer.read(Pad::idle, 16 * ms).press == Press::none, "a near miss: nothing");
    pointer.move(well_off, 17 * ms);
    pointer.press(Button::left, 18 * ms);
    expect(pointer.read(Pad::idle, 19 * ms).press == Press::back, "off the menu: back");

    show_menu(pointer, 20 * ms);
    pointer.move(on_row_0, 21 * ms);
    pointer.press(Button::right, 22 * ms);
    read = pointer.read(Pad::idle, 23 * ms);
    expect(read.press == Press::back && !read.row, "the right button: back, the cursor left alone");
}

void a_click_after_resting() {
    MenuPointer pointer;
    show_menu(pointer, 0);
    pointer.move(on_row_1, 1 * ms);
    for (std::uint64_t at = 100; at <= 5000; at += 100)
        show_menu(pointer, at * ms);
    pointer.press(Button::left, 5001 * ms);
    const auto read = pointer.read(Pad::idle, 5002 * ms);
    expect(read.press == Press::confirm && read.row == 1, "a click is on the row under it, however long it rested");
}

void an_answer_forgets_the_rows() {
    MenuPointer pointer;
    show_menu(pointer, 0);
    pointer.move(on_row_1, 1 * ms);
    static_cast<void>(pointer.read(Pad::answered, 2 * ms));
    expect(!pointer.read(Pad::idle, 3 * ms).row, "the next menu is not moved by the last one's rows");
    pointer.press(Button::left, 4 * ms);
    expect(pointer.read(Pad::idle, 5 * ms).press == Press::none, "nor answered");
    expect(pointer.active(6 * ms), "the mouse is still the menu's");
    show_menu(pointer, 7 * ms);
    expect(pointer.read(Pad::idle, 8 * ms).row == 1, "until rows are shown again");
}

void the_last_widget_has_it() {
    MenuPointer pointer;
    pointer.begin_frame();
    pointer.begin_widget();
    pointer.add_row(5, {0, 0, 320, 240});
    pointer.begin_widget();
    pointer.add_row(0, {200, 100, 54, 24});
    pointer.frame_shown(0);
    pointer.move(MenuPoint{210, 110}, 1);
    expect(pointer.read(Pad::idle, 2).row == 0, "a prompt over a list");
    pointer.move(MenuPoint{10, 10}, 3);
    expect(!pointer.read(Pad::idle, 4).row, "the list under it is not pointed at");
}

void an_area_is_not_off_the_menu() {
    MenuPointer pointer;
    pointer.begin_frame();
    pointer.begin_widget();
    pointer.add_row(0, {25, 39, 124, 24});
    pointer.add_area({174, 39, 128, 24});
    pointer.frame_shown(0);
    pointer.move(MenuPoint{250, 50}, 1);
    pointer.press(Button::left, 2);
    expect(pointer.read(Pad::idle, 3).press == Press::none, "a click on the values does nothing");
}

void the_wheel() {
    MenuPointer pointer;
    show_menu(pointer, 0);
    pointer.scroll(0.6f);
    expect(pointer.read(Pad::idle, 1).scroll == 0, "part of a notch");
    pointer.scroll(0.6f);
    expect(pointer.read(Pad::idle, 2).scroll == 1, "adds up");
    pointer.scroll(-2);
    expect(pointer.read(Pad::moved, 3).scroll == 0, "spent by a read that cannot use it");
    expect(pointer.read(Pad::idle, 4).scroll == 0, "and not kept");
    pointer.scroll(std::nanf(""));
    expect(pointer.read(Pad::idle, 5).scroll == 0, "not a number: nothing");
}

void nothing_to_point_at() {
    MenuPointer pointer;
    expect(!pointer.active(0), "before any menu");
    show_menu(pointer, 0);
    expect(pointer.active(1), "a menu");
    expect(!pointer.active(MenuPointer::stale_ns), "one no longer drawn");
    pointer.begin_frame();
    pointer.frame_shown(1);
    expect(!pointer.active(2), "a panel without rows");
    pointer.move(on_row_1, 3);
    show_menu(pointer, 4);
    expect(!pointer.read(Pad::idle, 5).row, "a menu opening leaves the cursor where the game puts it");
    expect(pointer.on_a_row(5) && !pointer.on_a_row(4 + MenuPointer::stale_ns), "on a row while it is shown");
}
} // namespace

int main() {
    hover_moves_the_cursor();
    whichever_moved_last();
    clicks();
    a_click_after_resting();
    an_answer_forgets_the_rows();
    the_last_widget_has_it();
    an_area_is_not_off_the_menu();
    the_wheel();
    nothing_to_point_at();
    if (failures == 0)
        std::printf("menu pointer: all passed\n");
    return failures == 0 ? 0 : 1;
}
