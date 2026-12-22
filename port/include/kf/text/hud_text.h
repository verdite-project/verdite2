#ifndef KF_TEXT_HUD_TEXT_H
#define KF_TEXT_HUD_TEXT_H

// The short messages in play (LEVEL UP, LOCKED, 36 GOLD): one page of video
// memory, two columns of eighteen cells, message i at column i / 18, row i % 18.

#include <kf/text/disc_text.h>
#include <kf/text/font.h>
#include <kf/text/picture_text.h>

#include <array>
#include <cstddef>
#include <string_view>

namespace kf::text {
inline constexpr int hud_page_x = 704, hud_page_y = 256;
inline constexpr std::size_t hud_message_count = 36;
using HudMessages = std::array<std::u16string_view, hud_message_count>;

// The page with these messages, in its own palette. A message too wide for its
// cell is set tighter, its spaces first.
[[nodiscard]] IndexedImage letter_hud_page(const HudMessages &messages, const Font &menu, const Palette &menu_palette,
                                           const Palette &page_palette, LetterSpacing spacing);
} // namespace kf::text

#endif // KF_TEXT_HUD_TEXT_H
