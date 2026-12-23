#include "theme.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>

namespace kf {
namespace {
constexpr u32 black = 0x000000, white = 0xFFFFFF;
constexpr double text_contrast = 4.5; // WCAG AA

u32 channel(u32 rgb, u32 shift) { return (rgb >> shift) & 0xFFu; }

// from moved the given part of the way to another colour.
u32 mixed(u32 from, u32 to, double part) {
    u32 made = 0;
    for (const u32 shift : {16u, 8u, 0u}) {
        const double at = std::lerp(channel(from, shift), channel(to, shift), part);
        made |= static_cast<u32>(std::lround(at)) << shift;
    }
    return made;
}

double luminance(u32 rgb) {
    const auto linear = [rgb](u32 shift) {
        const double value = channel(rgb, shift) / 255.0;
        return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(16) + 0.7152 * linear(8) + 0.0722 * linear(0);
}

// main's (RecompOne's Theme.cs), after the port's own.
u32 accent_colour(InterfaceAccent accent) {
    switch (accent) {
    case InterfaceAccent::gold: return 0xE8CC8A;
    case InterfaceAccent::blue: return 0x3B82F6;
    case InterfaceAccent::purple: return 0x8B5CF6;
    case InterfaceAccent::crimson: return 0xE1385C;
    case InterfaceAccent::emerald: return 0x22A06B;
    case InterfaceAccent::amber: return 0xD98324;
    case InterfaceAccent::teal: return 0x14A3AD;
    case InterfaceAccent::slate: return 0x64748B;
    }
    return 0xE8CC8A;
}
u32 background_colour(InterfaceBackground background) {
    switch (background) {
    case InterfaceBackground::navy: return 0x10121E;
    case InterfaceBackground::dark: return 0x1B1B1D;
    case InterfaceBackground::black: return 0x000000;
    case InterfaceBackground::gray: return 0x3A3A3E;
    case InterfaceBackground::light: return 0xF2F2F4;
    }
    return 0x10121E;
}

// The end of black and white that stands out more on a colour.
u32 far_from(u32 rgb) { return colour_contrast(rgb, white) >= colour_contrast(rgb, black) ? white : black; }

u32 readable(u32 text, u32 on) {
    constexpr int steps = 20;
    const u32 end = far_from(on);
    for (int step = 0; step < steps; ++step)
        if (const u32 tried = mixed(text, end, static_cast<double>(step) / steps);
            colour_contrast(tried, on) >= text_contrast)
            return tried;
    return end;
}

enum class Role : u8 {
    accent,        // amount: how far it goes to black
    accent_ground, // behind a chosen thing: the background with this much accent
    surface,       // amount: how far from the background to the text's end; below 0, to black
    text,          // amount: how far from the text to the background, still readable
    off,           // the same for what cannot be chosen, which need not be
};
struct Swatch {
    u32 rgb;
    Role role;
    double amount;
};
constexpr std::array<Swatch, 21> palette = {{
    {0xE8CC8A, Role::accent, 0},
    {0xC8AE74, Role::accent, 0.12},
    {0xA88F5C, Role::accent, 0.25},
    {0x2E2A1C, Role::accent_ground, 0.22},
    {0x17150E, Role::accent_ground, 0.10},
    {0x10121E, Role::surface, 0},
    {0x0D0F19, Role::surface, -0.10},
    {0x07080E, Role::surface, -0.25},
    {0x06070C, Role::surface, -0.30},
    {0x262A3E, Role::surface, 0.13},
    {0x34384E, Role::surface, 0.18},
    {0x545A7A, Role::surface, 0.32},
    {0xFFFFFF, Role::text, 0},
    {0xF4EEDC, Role::text, 0.03},
    {0xE6E0CC, Role::text, 0.10},
    {0xC8C2AE, Role::text, 0.20},
    {0xC4BEAA, Role::text, 0.22},
    {0x8F8B9C, Role::text, 0.42},
    {0x6F6C80, Role::off, 0.55},
    {0x55536A, Role::off, 0.62},
    {0xD9A05A, Role::accent, 0.05},
}};

u32 surface(u32 background, double amount) {
    // A light window is shaded less: the same step to black shows more there.
    constexpr double light_part = 0.35;
    if (amount >= 0)
        return mixed(background, far_from(background), amount);
    return mixed(background, black, far_from(background) == black ? -amount * light_part : -amount);
}

bool hex_digits(std::string_view text) {
    return std::ranges::all_of(text, [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
}
} // namespace

double colour_contrast(u32 rgb, u32 other_rgb) {
    const double one = luminance(rgb), other = luminance(other_rgb);
    return (std::max(one, other) + 0.05) / (std::min(one, other) + 0.05);
}

u32 themed_colour(u32 rgb, const Theme &theme) {
    const auto swatch = std::ranges::find(palette, rgb, &Swatch::rgb);
    if (swatch == palette.end() || theme == Theme{})
        return rgb;
    const u32 background = background_colour(theme.background);
    const u32 accent = accent_colour(theme.accent);
    const bool own_background = theme.background == InterfaceBackground::navy;
    switch (swatch->role) {
    case Role::accent:
        return own_background && theme.accent == InterfaceAccent::gold
                   ? rgb
                   : readable(mixed(accent, black, swatch->amount), background);
    case Role::accent_ground: return mixed(background, accent, swatch->amount);
    case Role::surface: return own_background ? rgb : surface(background, swatch->amount);
    case Role::text:
        return own_background ? rgb : readable(mixed(far_from(background), background, swatch->amount), background);
    case Role::off: return own_background ? rgb : mixed(far_from(background), background, swatch->amount);
    }
    return rgb;
}

std::string themed_sheet(std::string_view rcss, const Theme &theme) {
    constexpr std::size_t digits = 6;
    std::string made;
    made.reserve(rcss.size());
    while (!rcss.empty()) {
        const std::size_t hash = std::min(rcss.find('#'), rcss.size());
        made.append(rcss.substr(0, hash));
        rcss.remove_prefix(hash);
        const std::string_view colour = rcss.substr(0, digits + 1);
        if (colour.size() == digits + 1 && hex_digits(colour.substr(1))) {
            u32 rgb = 0;
            std::from_chars(colour.data() + 1, colour.data() + colour.size(), rgb, 16);
            rgb = themed_colour(rgb, theme);
            constexpr std::string_view hex = "0123456789abcdef";
            made.push_back('#');
            for (int shift = 20; shift >= 0; shift -= 4)
                made.push_back(hex[(rgb >> static_cast<u32>(shift)) & 0xFu]);
            rcss.remove_prefix(digits + 1);
        } else if (!rcss.empty()) {
            made.push_back('#');
            rcss.remove_prefix(1);
        }
    }
    return made;
}
} // namespace kf
