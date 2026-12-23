#ifndef KF_PLATFORM_INTERFACE_H
#define KF_PLATFORM_INTERFACE_H

// The port's own windows over the game's picture (settings, the debug panel,
// the first run's setup, the map) and its notices, drawn by libverdite's
// interface layer (verdite/ui.h) as one frame for the renderer to draw over
// each picture. What the windows are is port/src/interface's business: the host
// hands over its events and asks what the game may still have. RmlUi is started
// with the first thing shown, so a run that opens nothing pays nothing. Game
// thread (the host's events are pumped there).

#include <SDL3/SDL_events.h>

#include <string>
#include <string_view>
#include <vector>

namespace verdite::ui {
struct Frame;
}

namespace kf {
// After the window exists. KF_UISCALE=X sets and saves interface.scale.
void interface_start(SDL_Window *window);
void interface_stop();
// Often: opens a window that has something to say, once no other is open.
void interface_poll();

// One of the window's events: true when the interface took it, and the game must
// not see it. It hears of every key first, as its windows open by keys.
bool interface_event(const SDL_Event &event);

// What an open window keeps from the game.
enum class InputClaim : unsigned char {
    none,    // nothing: the game plays on
    pointer, // the mouse, so mouse look lets it go; keys and pad are still the game's
    all,     // every input, and the game stands still
};
InputClaim interface_claim();
// Whether there is anything to draw: pictures are then shown at the display's
// pace even while the game gives none.
bool interface_shown();
// Laid out for a window of this size in pixels; null while there is nothing to draw.
const verdite::ui::Frame *interface_frame(int width_px, int height_px);

// A line at the top right for a few seconds ("Noclip on").
void interface_notice(std::string_view text);

// A window by its name ("settings", "debug"...): false when there is none, or
// its feature is off.
bool interface_open(std::string_view window);
bool interface_close(std::string_view window);
// The open windows, each with what it says it shows, for the agent.
struct OpenWindow {
    std::string name;
    std::string showing; // "Display > Resolution"
};
std::vector<OpenWindow> interface_windows();
} // namespace kf

#endif // KF_PLATFORM_INTERFACE_H
