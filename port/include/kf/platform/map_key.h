#ifndef KF_PLATFORM_MAP_KEY_H
#define KF_PLATFORM_MAP_KEY_H

// The map key: M (controls.map_key), or a DualShock 4 or DualSense touchpad,
// opens the game's own map as the ITEM page does for a held map item; pressed
// again it closes it. The map's viewer returns on any pad button, so a press
// while it is up holds Circle briefly. Verdite2's MapKey, on the decomp.
// Game thread throughout (the host's events are pumped there).

#include <kf/platform/types.h>

#include <cstdint>

namespace kf {
// The key or touchpad went down.
void map_key_pressed();
// The pad buttons the map key holds now, to OR into the pad word.
u32 map_key_buttons();
// Between two of GAME's updates: opens the map if it was asked for. Returns
// when it is closed.
void map_key_between_updates();

// What a press does: open the map or close it, depending on whether it is up.
enum class MapPress : u8 { open, close };
inline MapPress map_press_meaning(bool map_open) { return map_open ? MapPress::close : MapPress::open; }
// Circle, for close_hold_ns after a closing press at pressed_ns.
inline constexpr u32 map_close_button = 0x20;
inline constexpr std::uint64_t map_close_hold_ns = 100'000'000;
inline u32 map_close_buttons(std::uint64_t pressed_ns, std::uint64_t now_ns) {
    return now_ns - pressed_ns < map_close_hold_ns ? map_close_button : 0;
}
}

#endif // KF_PLATFORM_MAP_KEY_H
