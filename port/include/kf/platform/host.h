#ifndef KF_PLATFORM_HOST_H
#define KF_PLATFORM_HOST_H

#include <kf/platform/analog.h>
#include <kf/platform/gyro.h>
#include <kf/platform/item_turn.h>
#include <kf/platform/types.h>

#include <optional>
#include <string>
#include <vector>

namespace kf {
struct GameFrame;
struct Settings;
class CardIcon;
class MenuPointer;
class PreviewDrag;
struct PictureRect;

// user_folder: where compiled shader pipelines are kept between runs; "" keeps none.
// The window's icon, once it is there.
void host_set_icon(const CardIcon &icon);
bool host_start(const char *title, const std::string &user_folder);
void host_shutdown();
// F11: covers the screen or goes back to a window, saved at once.
void host_toggle_fullscreen();
// The window as the window system has it now, in pixels.
struct HostWindow {
    int width, height;
    bool fullscreen, borderless;
};
HostWindow host_window();
// Where the game's picture is in the window, in its pixels; nothing while there is none.
std::optional<PictureRect> host_picture_place();
// Takes the display and mouse options as they are now; before host_start
// nothing, as the start reads them itself.
void host_apply_settings(const Settings &settings);
// Services window, input and audio events. Never re-enters game code.
void host_poll();
std::uint64_t host_clock_ns();
// 60 Hz ticks of the shared host clock; focus pauses are excluded.
std::uint64_t host_clock_tick();
void host_wait_until_tick(std::uint64_t deadline);
void host_wait_frame();
// Waits until the host clock reaches target_ns.
void host_wait_until_ns(std::uint64_t target_ns);
// Lets the host clock move on by idle_ns: for an original loop that spins on the pad.
void host_idle_ns(std::uint64_t idle_ns);
// Turbo: the clock moves only when the game waits, never with the wall clock, and nothing
// sleeps, so a seeded run plays as fast as the machine allows and replays exactly. Set
// before host_start.
void host_set_turbo(bool turbo);
bool host_turbo();
// Mouse look motion in pixels, right and down positive, as if the captured
// mouse had moved: for the agent. Ignored while mouse look is off.
void host_mouse_motion(float dx, float dy);
// Drops the motion the game has not taken yet: a save state was loaded.
void host_drop_mouse_motion();
// The mouse on the game's menus (menu_pointer.h): moved and pressed by the
// window's events, and told what the menus draw by GAME.
MenuPointer &host_menu_pointer();
// The mouse's hold on the menu's item preview (preview_drag.h), fed the same way.
PreviewDrag &host_preview_drag();
// Moves the mouse to a place in the picture, in the game's pixels, through the
// window's events: for the agent.
void host_point(float x, float y);
// The same in the window's pixels.
void host_point_window(float x_px, float y_px);
// While an item is held up the mouse is its hand, as it is the view in play:
// captured, if mouse look is on. Off drops the motion nobody took.
void host_set_mouse_for_item(bool held);
// The mouse's motion since the last call, scaled and inverted as the look's.
MouseTurn host_take_mouse_turn();
// Held PlayStation digital pad buttons, active-high, in the documented bit layout.
u32 host_read_pad();
// The gamepad's sticks (or the agent's), -1 to 1, right and down positive.
RawSticks host_read_sticks();
// Whether the mouse is the view now, and not a pointer.
[[nodiscard]] bool host_mouse_captured();
// A gamepad that is plugged in. Two of one model cannot be told apart from run to run.
struct GamepadDevice {
    std::string model; // SDL's GUID: what controls.gamepad keeps
    std::string name;
};
[[nodiscard]] std::vector<GamepadDevice> host_gamepads();
// Whether a keyboard key (an SDL keycode) or a gamepad button (an
// SDL_GamepadButton) is held, whatever it is bound to.
bool host_key_down(u32 key);
bool host_pad_button_down(int button);
// The pad's gyroscope turn since the last call (gyro.h); empty without one.
GyroTurn host_take_gyro();
// A finished picture, for the renderer. A world picture is then shown by the frames drawn
// between updates, while the game waits, if the frame rate is above the world's.
void host_submit(const GameFrame &frame);
// Whether it would be: such a picture is best handed over as soon as it is drawn.
bool host_draws_between_updates();
// Shows the picture last submitted, unless the frames between updates do.
void host_present();
// Pictures shown since the start: for the agent.
std::uint64_t host_pictures_shown();
// Writes the display as drawn, at the renderer's resolution, as a PPM; false
// when nothing is displayed or path cannot be written.
bool host_write_picture(const char *path);
// The same for the whole window, the interface over the picture.
bool host_write_window(const char *path);
[[noreturn]] void host_fail(const char *message);
}

#endif // KF_PLATFORM_HOST_H
