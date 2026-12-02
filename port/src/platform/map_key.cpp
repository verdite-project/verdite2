#include <kf/platform/map_key.h>
#include <kf/platform/game_bridge.h>
#include <kf/platform/host.h>

#include <cstdio>

namespace kf {
namespace {
bool open_requested;
bool map_open;
std::uint64_t close_pressed_ns;
bool close_pressed;
} // namespace

void map_key_pressed() {
    if (map_press_meaning(map_open) == MapPress::open) {
        open_requested = true;
        return;
    }
    close_pressed_ns = host_clock_ns();
    close_pressed = true;
}

u32 map_key_buttons() {
    if (!close_pressed)
        return 0;
    const u32 buttons = map_close_buttons(close_pressed_ns, host_clock_ns());
    if (buttons == 0)
        close_pressed = false;
    return buttons;
}

void map_key_between_updates() {
    if (!open_requested)
        return;
    open_requested = false;
    map_open = true;
    const char *why = kf_game_open_map();
    map_open = false;
    close_pressed = false;
    if (why)
        std::fprintf(stderr, "kf2: map: %s\n", why);
}
} // namespace kf
