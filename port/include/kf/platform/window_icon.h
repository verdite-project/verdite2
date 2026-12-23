#ifndef KF_PLATFORM_WINDOW_ICON_H
#define KF_PLATFORM_WINDOW_ICON_H

// The icon on the game's window and, on Linux, in the player's icon theme: what
// a launcher shows for the AppImage's entry, which ships none, and what a
// Wayland desktop that takes no icon from a window looks up. main's WindowIcon
// and DesktopEntry.

#include <kf/platform/card_icon.h>

#include <string>
#include <string_view>

struct SDL_Window;

namespace kf {
// Every size a desktop asks for, so none of them is a scaled picture.
void window_icon_show(SDL_Window *window, const CardIcon &icon);

// Linux: writes the sizes under XDG_DATA_HOME, those that are not there
// already. An AppImage no desktop entry is known for gets one. Elsewhere nothing.
void desktop_icon_publish(const CardIcon &icon);

// The entry for a program at path, which may hold any character.
[[nodiscard]] std::string desktop_entry_text(std::string_view path);
} // namespace kf

#endif // KF_PLATFORM_WINDOW_ICON_H
