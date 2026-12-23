#include <kf/text/font_characters.h>

#include <kf/platform/types.h>

namespace kf::text {
std::u16string font_characters(std::string_view utf8) {
    std::u16string text;
    for (std::size_t i = 0; i < utf8.size();) {
        const auto byte = [&](std::size_t at) { return static_cast<u8>(at < utf8.size() ? utf8[at] : 0); };
        const u8 lead = byte(i);
        if (lead < 0x80) {
            text += static_cast<char16_t>(lead);
            i += 1;
        } else if ((lead & 0xE0) == 0xC0 && (byte(i + 1) & 0xC0) == 0x80) {
            text += static_cast<char16_t>(((lead & 0x1F) << 6) | (byte(i + 1) & 0x3F));
            i += 2;
        } else if ((lead & 0xF0) == 0xE0 && (byte(i + 1) & 0xC0) == 0x80 && (byte(i + 2) & 0xC0) == 0x80) {
            text += static_cast<char16_t>(((lead & 0x0F) << 12) | ((byte(i + 1) & 0x3F) << 6) | (byte(i + 2) & 0x3F));
            i += 3;
        } else if ((lead & 0xF8) == 0xF0 && (byte(i + 1) & 0xC0) == 0x80 && (byte(i + 2) & 0xC0) == 0x80 &&
                   (byte(i + 3) & 0xC0) == 0x80) { // two characters no font has
            const u32 above = (static_cast<u32>(lead & 0x07) << 18 | static_cast<u32>(byte(i + 1) & 0x3F) << 12 |
                               static_cast<u32>(byte(i + 2) & 0x3F) << 6 | static_cast<u32>(byte(i + 3) & 0x3F)) -
                              0x10000;
            text += static_cast<char16_t>(0xD800 | (above >> 10 & 0x3FF));
            text += static_cast<char16_t>(0xDC00 | (above & 0x3FF));
            i += 4;
        } else {
            break;
        }
    }
    return text;
}
} // namespace kf::text
