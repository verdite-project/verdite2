#ifndef KF_PLATFORM_INTERFACE_OPTIONS_H
#define KF_PLATFORM_INTERFACE_OPTIONS_H

// The interface's settings (kf/platform/interface.h), apart so what only reads settings needs no SDL.

#include <kf/platform/types.h>

namespace kf {
// gold on navy is the port's own; the others are main's.
enum class InterfaceAccent : u8 { gold, blue, purple, crimson, emerald, amber, teal, slate };
enum class InterfaceBackground : u8 { navy, dark, black, gray, light };
// Of the port's windows; the game's own is text.language.
enum class InterfaceLanguage : u8 { english, portuguese, spanish }; // as in Brazil and in Latin America

struct InterfaceOptions {
    InterfaceLanguage language = InterfaceLanguage::english; // interface.language
    float scale = 1.0f;    // interface.scale: every window's size, 0.5 to 3
    InterfaceAccent accent = InterfaceAccent::gold;             // interface.accent
    InterfaceBackground background = InterfaceBackground::navy; // interface.background
    bool show_fps = false; // interface.show_fps: pictures shown a second, top left
    bool update_check = true; // interface.update_check: ask GitHub for a newer release at start
    bool language_asked = false; // interface.language_asked: the first start's question was answered
    int setup_seen = 0;    // interface.setup_seen: the setup's version last finished or skipped
};
} // namespace kf

#endif // KF_PLATFORM_INTERFACE_OPTIONS_H
