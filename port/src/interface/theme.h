#ifndef KF_INTERFACE_THEME_H
#define KF_INTERFACE_THEME_H

// The interface's colours. res/style.rcss and what is drawn by hand are written in one palette, gold on
// navy; a theme says what each of its colours becomes. Text stays readable on whatever is behind it.

#include <kf/platform/interface_options.h>
#include <kf/platform/types.h>

#include <string>
#include <string_view>

namespace kf {
struct Theme {
    InterfaceAccent accent = InterfaceAccent::gold;
    InterfaceBackground background = InterfaceBackground::navy;
    bool operator==(const Theme &) const = default;
};

// 0xRRGGBB. A colour that is not in the palette (black shadows, the ember of a slot that listens) stays.
[[nodiscard]] u32 themed_colour(u32 rgb, const Theme &theme);
// A style sheet with each #rrggbb and #rrggbbaa in it so changed; the alpha stays.
[[nodiscard]] std::string themed_sheet(std::string_view rcss, const Theme &theme);

// WCAG's contrast of two colours, 1 to 21.
[[nodiscard]] double colour_contrast(u32 rgb, u32 other_rgb);
} // namespace kf

#endif // KF_INTERFACE_THEME_H
