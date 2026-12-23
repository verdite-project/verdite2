#ifndef KF_PLATFORM_WINDOW_ICON_H
#define KF_PLATFORM_WINDOW_ICON_H

// The icon on the game's window and on the desktop. On Linux that is the player's icon theme: what
// a launcher shows for the AppImage's entry, which ships none, and what a
// Wayland desktop that takes no icon from a window looks up. main's WindowIcon,
// DesktopEntry and ShortcutIcon.

#include <kf/platform/card_icon.h>

#include <future>
#include <string>
#include <string_view>

struct SDL_Window;

namespace kf {
// Every size a desktop asks for, so none of them is a scaled picture.
void window_icon_show(SDL_Window *window, const CardIcon &icon);

// Linux: writes the sizes under XDG_DATA_HOME, those that are not there
// already. An AppImage no desktop entry is known for gets one.
// Windows: writes icon.ico into user_folder and gives it to the shortcuts to this
// program on the desktop, in the Start menu and on the taskbar, on a thread of
// its own. What is returned waits for that when it goes.
[[nodiscard]] std::future<void> desktop_icon_publish(const CardIcon &icon, const std::string &user_folder);

// The entry for a program at path, which may hold any character.
[[nodiscard]] std::string desktop_entry_text(std::string_view path);
} // namespace kf

#endif // KF_PLATFORM_WINDOW_ICON_H
