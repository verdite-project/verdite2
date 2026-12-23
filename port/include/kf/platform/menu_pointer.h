#ifndef KF_PLATFORM_MENU_POINTER_H
#define KF_PLATFORM_MENU_POINTER_H

// Pointing at the game's menus: which row the mouse is over, and what a click
// means there. Verdite2's MenuMouse, on the decomp.
//
// The game's widgets say where they draw each row, frame by frame, and the rows
// of the last frame shown are what the mouse is tested against: the rectangle
// the game drew, never a guess at one. The last widget drawn in a frame takes
// the pointer (a prompt over a list). The menu's one pad read then asks what
// the mouse did, once.
//
// Whichever device moved last has the cursor: a mouse that moved carries it to
// the row it is over, for idle_ns; a pad press that moves the cursor takes it
// back until the mouse moves again. A click is on the row under it either way.
//
// Knows nothing of the window, the pad or the game: positions are in the game's
// pixels, and time is passed in. Game thread.

#include <kf/platform/types.h>

#include <cstdint>
#include <optional>
#include <vector>

namespace kf {
struct MenuRect {
    int x, y, width, height;
};
struct MenuPoint {
    float x, y;
};

class MenuPointer {
public:
    // A mouse left alone this long no longer moves the cursor.
    static constexpr std::uint64_t idle_ns = 2'000'000'000;
    // Rows drawn longer ago than this are no longer on screen.
    static constexpr std::uint64_t stale_ns = 500'000'000;
    // How far outside the widget a left click is a click off the menu, which
    // backs out; nearer is a miss, between two rows say, and does nothing.
    static constexpr int edge_slack_px = 8;

    enum class Button : u8 { left, right };
    enum class Press : u8 { none, confirm, back };
    struct Read {
        std::optional<int> row; // where the cursor belongs; empty leaves it
        Press press = Press::none;
        int scroll = 0; // whole wheel notches, toward the list's top positive
    };
    enum class Pad : u8 { idle, moved, answered }; // moved the cursor; confirmed or backed out

    // The mouse. at is empty while it is not over the picture.
    void move(std::optional<MenuPoint> at, std::uint64_t now_ns);
    void press(Button button, std::uint64_t now_ns); // where it last moved to
    void scroll(float notches);

    // The menu's drawing: a frame, the widgets in it in drawing order, and
    // each one's rows. An area is part of the widget but no row: a click there
    // does nothing.
    void begin_frame();
    void begin_widget();
    void add_row(int row, MenuRect rect);
    void add_area(MenuRect rect);
    void frame_shown(std::uint64_t now_ns);

    // Whether there is a widget to point at. While there is none, the mouse's
    // buttons and wheel are for someone else.
    bool active(std::uint64_t now_ns) const;
    // Whether the mouse is on one of its rows.
    bool on_a_row(std::uint64_t now_ns) const;

    // The menu's pad read: what the mouse asks for since the last one. An
    // answer, the mouse's or the pad's, forgets the rows until the next frame
    // is shown, as the menu that comes after it is not the one they belong to.
    Read read(Pad pad, std::uint64_t now_ns);

private:
    struct Row {
        int row;
        MenuRect rect;
    };
    struct Widget {
        std::vector<Row> rows;
        std::vector<MenuRect> areas;
        bool present = false;
    };
    std::optional<int> row_at(MenuPoint at) const;
    bool off_the_widget(MenuPoint at) const;

    Widget drawing_, shown_;
    std::uint64_t shown_at_ns_ = 0;
    std::optional<MenuPoint> at_;
    std::uint64_t moved_at_ns_ = 0;
    bool has_cursor_ = false; // the mouse moved after the pad did
    Press pressed_ = Press::none;
    std::optional<int> pressed_row_;
    float notches_ = 0;
};
} // namespace kf

#endif // KF_PLATFORM_MENU_POINTER_H
