#include <kf/platform/agent.h>
#include <kf/platform/area_map.h>
#include <kf/platform/analog.h>
#include <kf/platform/debug_tools.h>
#include <kf/platform/game_bridge.h>
#include <kf/platform/game_hooks.h>
#include <kf/platform/mouse_look.h>
#include <kf/platform/save_states.h>
#include <kf/platform/settings.h>
#include <kf/platform/far_cells.h>
#include <kf/platform/flash_recorder.h>
#include <kf/platform/frame_schedule.h>
#include <kf/text/japanese_disc.h>
#include <kf/platform/fuzz.h>
#include <kf/audio/sound.h>
#include <kf/platform/bound_key.h>
#include <kf/platform/controls.h>
#include <kf/platform/host.h>
#include <kf/platform/interface.h>
#include <kf/platform/look_lead.h>
#include <kf/platform/map_key.h>
#include <kf/platform/pad_rumble.h>
#include <kf/platform/shortcuts.h>
#include <kf/platform/update_check.h>
#include <kf/platform/window_icon.h>
#include <kf/platform/menu_mouse.h>
#include <kf/platform/menu_pointer.h>
#include <kf/platform/preview_drag.h>
#include <kf/platform/profiler.h>
#include <kf/psx/drawing.h>
#include <kf/renderer/backend.h>
#include <kf/renderer/constants.h>
#include <kf/renderer/picture_rect.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string_view>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

namespace kf {
namespace {
// The settings the bindings were made from.
struct BoundInputs {
    KeyLists keys, buttons;
    std::string map_key;
    bool mouse_look = true;
    bool operator==(const BoundInputs &) const = default;
};

struct HostState {
    BoundInputs bound;
    FarCells far_cells;
    float render_distance = FarCells::game_far_cells; // map cells
    bool hides_by_depth = false; // the picture has a depth buffer
    SDL_Window *window;
    SDL_Gamepad *gamepad;
    PadRumble rumble;
    std::string gamepad_model; // controls.gamepad: the only one opened, or "" for any
    InputState input;
    std::array<SDL_Keycode, SDL_SCANCODE_COUNT> pressed_keys;
    bool fullscreen = false, borderless = false; // as last asked of the window
    Uint64 covers_screen_by_ms = 0; // starting: the window waits this long for the focus before its mode; 0: started
    SDL_Keycode map_key = SDLK_UNKNOWN; // controls.map_key, resolved
    Uint64 epoch, paused_ns, pause_start;
    bool focused;
    bool paused; // the clock stands still: away from the window, or a window of the interface has every input
    bool away;   // focus was lost, and gameplay.pause_in_background
    bool covered = false;         // a window of the interface has every input
    Uint64 change_shown_by_ms = 0; // a setting changed behind it: the game runs until this
    int change_pictures_left = 0;  // or until it has given these
    bool turbo;
    std::uint64_t player_steered_ns; // when the player update last asked for an axis
    std::uint64_t look_updated_ns; // when the player update last asked for the turn
    MouseLook mouse_look;
    LookLead look_lead;
    int frame_rate = DisplayOptions::original_frame_rate; // display.frame_rate
    bool world_shown = false; // the picture last submitted is the world's
    std::uint64_t pictures_shown = 0, picture_shown_ns = 0;
    std::uint64_t pictures_given = 0, picture_given_ns = 0; // by the game (host_submit)
    Uint64 interface_shown_ns = 0; // on the wall clock: the game's may stand still
    bool picture_new = false; // submitted, and not shown yet
    FrameSchedule frames;     // drawn between updates
    bool mouse_captured;
    bool pointer_let_go; // by the capture key, until it or a click takes it back
    MenuPointer menu_pointer;
    PreviewDrag preview_drag;
    std::optional<MenuPoint> mouse_at; // in the game's pixels, also outside the picture
    bool mouse_for_item; // an item is held up, and the mouse turns it
    WheelSteps menu_wheel; // the wheel in the menus (menu_mouse.h)
    GyroAccumulator gyro;
    GyroAim gyro_aim;
    Uint64 gyro_sample_ns; // the last gyro sample's sensor time
    std::uint64_t turbo_clock_ns; // the clock under turbo
};
HostState host;
constexpr Uint64 ns_per_second = 1000000000;
constexpr Uint64 ns_per_millisecond = 1000000;
constexpr Uint64 clock_ticks_per_second = 60;
constexpr Uint64 paused_poll_interval_ns = 16 * ns_per_millisecond;
constexpr Uint64 change_shown_within_ms = 250;
constexpr Uint64 first_focus_within_ms = 500;
constexpr Uint64 maximum_wait_slice_ns = 8 * ns_per_millisecond;
constexpr u32 gamepad_axis_control_first = 100;
constexpr u32 gamepad_axis_positive_first = gamepad_axis_control_first + 1;
constexpr int gamepad_axis_deadzone = 16000;
// The mouse in the menus has controls of its own, apart from mouse look's.
constexpr u32 menu_mouse_button_first = 32; // + SDL_BUTTON_*
constexpr u32 menu_wheel_up = 64;
constexpr u32 menu_wheel_down = 65;
// The player update asks for its axes every game update; this long without
// a request, the game is in a menu or loading, and the left stick is a D-pad.
constexpr Uint64 player_steering_lapse_ns = 200 * ns_per_millisecond;
constexpr float stick_full_scale = 32767.0f;

void platform_yield(Uint64 nanoseconds) {
    const ProfileScope scope(ProfileSpot::sleep);
#ifdef __EMSCRIPTEN__
    emscripten_sleep(static_cast<unsigned>((nanoseconds + ns_per_millisecond - 1) / ns_per_millisecond));
#else
    SDL_DelayNS(nanoseconds);
#endif
}

// What a name of controls.keys is: a key, or a mouse button.
std::optional<Control> key_or_mouse_button(const std::string &name) {
    if (const auto button = mouse_button_named(name))
        return Control{InputDevice::mouse, *button};
    const SDL_Keycode code = SDL_GetKeyFromName(name.c_str());
    if (code == SDLK_UNKNOWN)
        return std::nullopt;
    return Control{InputDevice::keyboard, static_cast<u32>(code)};
}

// The Japanese release confirms with Circle and cancels with Cross. The keys,
// the mouse and the bindings keep what they mean.
Action pad_action(Action action) {
    if (!japanese_game())
        return action;
    if (action == Action::pad_cross)
        return Action::pad_circle;
    return action == Action::pad_circle ? Action::pad_cross : action;
}

void bind_inputs() {
    auto *input = &host.input;
    input->binding_count = 0;
    const bool mouse_look = host.mouse_look.options().enabled;
    for (const auto &binding : key_bindings(settings().keys, mouse_look)) {
        if (const auto control = key_or_mouse_button(binding.name))
            input_bind(input, *control, binding.action);
        else
            std::fprintf(stderr, "kf2: controls.keys.%s: no key named \"%s\"\n", pad_action_name(binding.action),
                         binding.name.c_str());
    }
    host.map_key = settings().map_key.empty() ? SDLK_UNKNOWN : SDL_GetKeyFromName(settings().map_key.c_str());
    if (!settings().map_key.empty() && host.map_key == SDLK_UNKNOWN)
        std::fprintf(stderr, "kf2: controls.map_key: no key named \"%s\"\n", settings().map_key.c_str());
    for (const u32 button : {SDL_BUTTON_LEFT, SDL_BUTTON_RIGHT})
        if (const auto action = menu_mouse_button(button))
            input_bind(input, {InputDevice::mouse, menu_mouse_button_first + button}, *action);
    input_bind(input, {InputDevice::mouse, menu_wheel_up}, Action::pad_up);
    input_bind(input, {InputDevice::mouse, menu_wheel_down}, Action::pad_down);
    // The gamepad: the defaults and the player's own; the triggers are axes.
    for (const auto &binding : button_bindings(settings().buttons)) {
        const SDL_GamepadAxis axis = SDL_GetGamepadAxisFromString(binding.name.c_str());
        if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
            input_bind(input, {InputDevice::gamepad, gamepad_axis_positive_first + static_cast<u32>(axis) * 2},
                       pad_action(binding.action));
            continue;
        }
        const SDL_GamepadButton button = SDL_GetGamepadButtonFromString(binding.name.c_str());
        if (button == SDL_GAMEPAD_BUTTON_INVALID) {
            std::fprintf(stderr, "kf2: controls.buttons.%s: no gamepad button named \"%s\"\n",
                         pad_action_name(binding.action), binding.name.c_str());
            continue;
        }
        input_bind(input, {InputDevice::gamepad, static_cast<u32>(button)}, pad_action(binding.action));
    }
}

// Streams the gamepad's gyroscope, if it has one (the item turn reads it).
void enable_gyro() {
    host.gyro_sample_ns = 0;
    if (host.gamepad && SDL_GamepadHasSensor(host.gamepad, SDL_SENSOR_GYRO) &&
        !SDL_SetGamepadSensorEnabled(host.gamepad, SDL_SENSOR_GYRO, true))
        std::fprintf(stderr, "kf2: the gamepad's gyroscope: %s\n", SDL_GetError());
}

std::string gamepad_model(SDL_JoystickID id) {
    std::array<char, 33> text{}; // 32 hexadecimal digits
    SDL_GUIDToString(SDL_GetGamepadGUIDForID(id), text.data(), static_cast<int>(text.size()));
    return text.data();
}

std::vector<SDL_JoystickID> gamepad_ids() {
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    if (!ids) {
        std::fprintf(stderr, "kf2: the gamepads: %s\n", SDL_GetError());
        return {};
    }
    std::vector<SDL_JoystickID> found(ids, ids + count);
    SDL_free(ids);
    return found;
}

bool gamepad_wanted(SDL_JoystickID id) {
    return host.gamepad_model.empty() || gamepad_model(id) == host.gamepad_model;
}

// Opens the first gamepad that is wanted, unless one is open.
void open_available_gamepad() {
    if (host.gamepad)
        return;
    for (const SDL_JoystickID id : gamepad_ids()) {
        if (gamepad_wanted(id))
            host.gamepad = SDL_OpenGamepad(id);
        if (host.gamepad)
            break;
    }
    enable_gyro();
}

void close_gamepad() {
    host.rumble.use(nullptr, RumbleDetail::motors);
    SDL_CloseGamepad(host.gamepad);
    host.gamepad = nullptr;
    input_disconnect(&host.input, InputDevice::gamepad);
    shortcuts_pad_held(0);
}

void choose_gamepad(const std::string &model) {
    host.gamepad_model = model;
    if (host.gamepad)
        close_gamepad();
    open_available_gamepad();
}

// The pad's buttons for a set of actions.
u32 pad_bits(u32 actions) {
    // Documented digital pad bit positions (active-high after the library's inversion).
    constexpr std::array<u32, static_cast<std::size_t>(Action::count)> bits = {
        1u << 12, 1u << 14, 1u << 15, 1u << 13, // up, down, left, right
        1u << 4, 1u << 5, 1u << 6, 1u << 7,     // triangle, circle, cross, square
        1u << 2, 1u << 0, 1u << 3, 1u << 1,     // L1, L2, R1, R2
        1u << 11, 1u << 8,                      // start, select
    };
    u32 buttons = 0;
    for (std::size_t i = 0; i < bits.size(); ++i)
        if (actions & action_bit(static_cast<Action>(i)))
            buttons |= bits[i];
    return buttons;
}

// A button of the gamepad, or a trigger, changed.
void gamepad_control(Control control, bool down) {
    input_button(&host.input, control, down);
    u32 held = 0;
    for (std::size_t i = 0; i < host.input.binding_count; ++i) {
        const InputBinding &binding = host.input.bindings[i];
        if (binding.down && binding.control.device == InputDevice::gamepad)
            held |= action_bit(binding.action);
    }
    shortcuts_pad_held(pad_bits(held));
}

bool player_steering();

SDL_Keycode capture_keycode(CaptureKey key) {
    switch (key) {
    case CaptureKey::none: break;
    case CaptureKey::escape: return SDLK_ESCAPE;
    case CaptureKey::tab: return SDLK_TAB;
    case CaptureKey::grave: return SDLK_GRAVE;
    case CaptureKey::f9: return SDLK_F9;
    case CaptureKey::f10: return SDLK_F10;
    case CaptureKey::f12: return SDLK_F12;
    }
    return SDLK_UNKNOWN;
}

// In menus the key keeps what it means there.
bool capture_key_taken(SDL_Keycode pressed) {
    const MouseLookOptions &mouse = host.mouse_look.options();
    if (pressed == SDLK_UNKNOWN || pressed != capture_keycode(mouse.capture_key) || !mouse.enabled || !player_steering())
        return false;
    host.pointer_let_go = !host.pointer_let_go;
    return true;
}

void process_keyboard_event(const SDL_KeyboardEvent &event) {
    if (event.repeat || event.scancode <= SDL_SCANCODE_UNKNOWN || event.scancode >= SDL_SCANCODE_COUNT)
        return;
    auto &pressed_key = host.pressed_keys[event.scancode];
    if (event.down) {
        if (pressed_key != SDLK_UNKNOWN)
            return;
        pressed_key = bound_key(event.scancode);
        if (pressed_key == SDLK_F11) {
            host_toggle_fullscreen();
            return;
        }
        if (capture_key_taken(pressed_key))
            return;
        const bool shift = host_key_down(SDLK_LSHIFT) || host_key_down(SDLK_RSHIFT);
        if (pressed_key == SDLK_F8 && !shift) {
            flash_recorder_key();
            return;
        }
        if (pressed_key != SDLK_UNKNOWN && debug_tools_key_down({pressed_key, shift}))
            return;
        if (pressed_key == SDLK_F2 && !shift) {
            save_states_save_key();
            return;
        }
        if (pressed_key == SDLK_F4 && !shift) {
            save_states_load_key();
            return;
        }
        if (pressed_key != SDLK_UNKNOWN && pressed_key == host.map_key)
            map_key_pressed();
        if (pressed_key != SDLK_UNKNOWN && !shortcuts_key_down(SDL_GetKeyName(pressed_key)))
            input_button(&host.input, {InputDevice::keyboard, pressed_key}, true);
    } else {
        const auto released_key = pressed_key;
        pressed_key = SDLK_UNKNOWN;
        if (released_key == SDLK_UNKNOWN)
            return;
        for (const auto held_key : host.pressed_keys)
            if (held_key == released_key)
                return;
        input_button(&host.input, {InputDevice::keyboard, released_key}, false);
    }
}

// Covers the screen the window is on, or uncovers it. The window system answers
// later, with a size event.
void apply_window_mode(const DisplayOptions &wanted) {
    const bool changed = wanted.fullscreen != host.fullscreen ||
                         (wanted.fullscreen && wanted.borderless != host.borderless);
    if (!changed)
        return;
    host.fullscreen = wanted.fullscreen;
    host.borderless = wanted.borderless;
    // No mode is a borderless window over the desktop. Fullscreen takes the
    // display at the desktop's own size and rate.
    const SDL_DisplayMode *mode = wanted.fullscreen && !wanted.borderless
                                      ? SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(host.window))
                                      : nullptr;
    if (!SDL_SetWindowFullscreenMode(host.window, mode) || !SDL_SetWindowFullscreen(host.window, wanted.fullscreen))
        std::fprintf(stderr, "kf2: the window mode did not change: %s\n", SDL_GetError());
}

// KWin never gives the keyboard, and so SDL never gives the pad, to a window that covers the screen before it
// has had the focus (seen 2026-12-22 on Wayland): the window opens small, and takes its mode once it has it.
// While the world stands still, so does the pad.
void update_rumble() {
    const auto detail = settings().bow_rumble.detailed ? RumbleDetail::full : RumbleDetail::motors;
    host.rumble.use(host.gamepad, detail);
    host.rumble.play(host.paused ? std::nullopt : bow_rumble_wave(), SDL_GetTicks());
}

void apply_first_window_mode() {
    if (!host.covers_screen_by_ms)
        return;
    const bool has_focus = (SDL_GetWindowFlags(host.window) & SDL_WINDOW_INPUT_FOCUS) != 0;
    if (!has_focus && SDL_GetTicks() < host.covers_screen_by_ms)
        return;
    host.covers_screen_by_ms = 0;
    apply_window_mode(settings().display);
}

// The menus (and loading) have the mouse while it is not the view.
bool in_menus() { return host.focused && !player_steering(); }

struct Picture {
    PictureShape shape;
    PictureRect rect; // in the window's pixels
};

// Where the picture was last shown; empty while there is none.
std::optional<Picture> shown_picture() {
    int width = 0, height = 0;
    if (!SDL_GetWindowSizeInPixels(host.window, &width, &height))
        return std::nullopt;
    const PictureShape shape{render_width, render_height, renderer_extra_columns()};
    const PictureRect rect = picture_rect(shape, width, height);
    if (rect.width <= 0 || rect.height <= 0)
        return std::nullopt;
    return Picture{shape, rect};
}

} // namespace

std::optional<PictureRect> host_picture_place() {
    const auto picture = shown_picture();
    return picture ? std::optional(picture->rect) : std::nullopt;
}

namespace {
// The mouse is at x, y in the window's coordinates (pixels less its density).
void point_at(float x, float y) {
    const float density = SDL_GetWindowPixelDensity(host.window);
    const PicturePoint window_point{x * density, y * density};
    std::optional<MenuPoint> at;
    host.mouse_at.reset();
    if (const auto picture = shown_picture()) {
        const PicturePoint anywhere = picture_plane_from_window(picture->shape, picture->rect, window_point);
        host.mouse_at = MenuPoint{anywhere.x, anywhere.y};
        if (const auto point = picture_from_window(picture->shape, picture->rect, window_point))
            at = MenuPoint{point->x, point->y};
    }
    if (host.preview_drag.held()) {
        if (host.mouse_at)
            host.preview_drag.move(*host.mouse_at);
        return; // the rows it passes over are not pointed at
    }
    host.menu_pointer.move(at, host_clock_ns());
}

// A mouse button while the mouse is not the view: the menu's pointer has it
// while there is a menu to point at, else it is the pad button it stands for.
void menu_mouse_button_event(const SDL_MouseButtonEvent &event) {
    const u32 button = event.button;
    if (!event.down) {
        if (button == SDL_BUTTON_LEFT)
            host.preview_drag.release();
        input_button(&host.input, {InputDevice::mouse, menu_mouse_button_first + button}, false);
        return;
    }
    if (!in_menus())
        return;
    // A row the model reaches over is still the menu's.
    if (button == SDL_BUTTON_LEFT && host.mouse_at && !host.menu_pointer.on_a_row(host_clock_ns()) &&
        host.preview_drag.press(*host.mouse_at, host_clock_ns()))
        return;
    if (!host.menu_pointer.active(host_clock_ns()))
        input_button(&host.input, {InputDevice::mouse, menu_mouse_button_first + button}, true);
    else if (button == SDL_BUTTON_LEFT || button == SDL_BUTTON_RIGHT)
        host.menu_pointer.press(button == SDL_BUTTON_LEFT ? MenuPointer::Button::left : MenuPointer::Button::right,
                                host_clock_ns());
}

void menu_wheel_event(const SDL_MouseWheelEvent &event) {
    if (host.mouse_captured || !in_menus())
        return;
    const float notches = event.direction == SDL_MOUSEWHEEL_FLIPPED ? -event.y : event.y;
    if (host.menu_pointer.active(host_clock_ns()))
        host.menu_pointer.scroll(notches);
    else
        host.menu_wheel.add(notches);
}

void pause() {
    host.pause_start = SDL_GetTicksNS();
    host.paused = true;
    sound_set_paused(true);
}

void resume() {
    host.paused_ns += SDL_GetTicksNS() - host.pause_start;
    host.paused = false;
    if (!host.covered)
        sound_set_paused(false);
}

// Lets go of all the game was holding: it will not hear the releases.
void clear_held_input() {
    input_clear(&host.input);
    shortcuts_pad_held(0);
    host.preview_drag.release();
    host.pressed_keys.fill(SDLK_UNKNOWN);
}

// Under a window that has every input the game stands still, but for the one
// update that shows a changed setting; the sound stays off for that.
void update_pause() {
    const bool covered = interface_claim() == InputClaim::all;
    if (covered && !host.covered)
        clear_held_input();
    if (covered != host.covered) {
        host.covered = covered;
        host.change_shown_by_ms = 0;
        sound_set_paused(covered || host.away);
    }
    const bool still = host.away || (covered && SDL_GetTicks() >= host.change_shown_by_ms);
    if (still && !host.paused)
        pause();
    else if (!still && host.paused)
        resume();
}

void process_event(const SDL_Event &event) {
    static const bool trace = std::getenv("KF_TRACE") != nullptr;
    if (trace && (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ||
                  event.type == SDL_EVENT_GAMEPAD_ADDED))
        std::fprintf(stderr, "kf2: input event %u key %d button %d\n", event.type,
                     event.type == SDL_EVENT_KEY_DOWN ? static_cast<int>(event.key.scancode) : -1,
                     event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN ? static_cast<int>(event.gbutton.button) : -1);
    if (interface_event(event))
        return;
    switch (event.type) {
    case SDL_EVENT_QUIT:
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        host_shutdown();
        std::exit(0);
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
        if (host.focused)
            process_keyboard_event(event.key);
        break;
    case SDL_EVENT_GAMEPAD_ADDED:
        open_available_gamepad();
        break;
    case SDL_EVENT_GAMEPAD_SENSOR_UPDATE:
        if (host.focused && host.gamepad && event.gsensor.which == SDL_GetGamepadID(host.gamepad) &&
            event.gsensor.sensor == SDL_SENSOR_GYRO) {
            const Uint64 at = event.gsensor.sensor_timestamp;
            if (host.gyro_sample_ns != 0 && at > host.gyro_sample_ns)
                host.gyro.add(event.gsensor.data[0], event.gsensor.data[1],
                              static_cast<float>(at - host.gyro_sample_ns) / static_cast<float>(ns_per_second));
            host.gyro_sample_ns = at;
        }
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        if (host.gamepad && event.gdevice.which == SDL_GetGamepadID(host.gamepad)) {
            close_gamepad();
            open_available_gamepad();
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        if (host.focused && host.gamepad && event.gbutton.which == SDL_GetGamepadID(host.gamepad) &&
            event.gbutton.down && event.gbutton.button == SDL_GAMEPAD_BUTTON_TOUCHPAD)
            map_key_pressed();
        if (host.focused && host.gamepad && event.gbutton.which == SDL_GetGamepadID(host.gamepad) && event.gbutton.down)
            debug_tools_pad_button_down(event.gbutton.button);
        if (host.focused && host.gamepad && event.gbutton.which == SDL_GetGamepadID(host.gamepad))
            gamepad_control({InputDevice::gamepad, event.gbutton.button}, event.gbutton.down);
        break;
    case SDL_EVENT_MOUSE_MOTION:
        if (host.mouse_captured)
            host.mouse_look.add_motion(event.motion.xrel, event.motion.yrel);
        else
            point_at(event.motion.x, event.motion.y);
        break;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        host.menu_pointer.move(std::nullopt, host_clock_ns());
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (host.mouse_captured)
            input_button(&host.input, {InputDevice::mouse, event.button.button}, event.button.down);
        else if (host.pointer_let_go && event.button.down)
            host.pointer_let_go = false; // the click only takes the pointer back
        else
            menu_mouse_button_event(event.button);
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        menu_wheel_event(event.wheel);
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        if (host.focused && host.gamepad && event.gaxis.which == SDL_GetGamepadID(host.gamepad)) {
            gamepad_control({InputDevice::gamepad, gamepad_axis_control_first + event.gaxis.axis * 2u},
                            event.gaxis.value < -gamepad_axis_deadzone);
            gamepad_control({InputDevice::gamepad, gamepad_axis_positive_first + event.gaxis.axis * 2u},
                            event.gaxis.value > gamepad_axis_deadzone);
        }
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        if (host.focused) {
            host.focused = false;
            host.away = settings().pause_in_background;
            clear_held_input();
        }
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        if (!host.focused) {
            host.focused = true;
            host.away = false;
        }
        break;
    case SDL_EVENT_WINDOW_EXPOSED:
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        if (event.window.windowID == SDL_GetWindowID(host.window))
            host_present();
        break;
    default:
        break;
    }
}

// KF_CAPTURE=DIRECTORY writes every KF_CAPTURE_INTERVAL-th (default 60th)
// presented display as a PPM image.
void capture_shown_picture() {
    static const char *directory = std::getenv("KF_CAPTURE");
    static const unsigned interval = [] {
        const char *value = std::getenv("KF_CAPTURE_INTERVAL");
        const int parsed = value ? std::atoi(value) : 0;
        return parsed > 0 ? static_cast<unsigned>(parsed) : 60u;
    }();
    static unsigned presented;
    if (!directory || presented++ % interval != 0)
        return;
    std::array<char, 512> path{};
    std::snprintf(path.data(), path.size(), "%s/frame%05u.ppm", directory, presented / interval);
    host_write_picture(path.data());
}

// Turbo shows the updates' pictures alone, unless KF_BETWEEN_FRAMES=1 asks for the rest, for
// a capture of them.
bool draws_between_updates() {
    static const bool in_turbo = std::getenv("KF_BETWEEN_FRAMES") != nullptr;
    const bool faster = host.frame_rate == DisplayOptions::uncapped_frame_rate || host.frame_rate > DisplayOptions::original_frame_rate;
    return faster && (!host.turbo || in_turbo);
}

bool frames_wanted() { return host.window && host.world_shown && draws_between_updates(); }

// 0: as fast as they are drawn, but for turbo, whose clock would then stand still.
std::uint64_t frame_period_ns() {
    if (host.frame_rate == DisplayOptions::uncapped_frame_rate)
        return host.turbo ? ns_per_millisecond : 0;
    return ns_per_second / static_cast<std::uint64_t>(host.frame_rate);
}

SVECTOR pending_look() {
    if (!player_steering())
        return {};
    return host.look_lead.pending({host.mouse_look.waiting(AnalogAxis::pitch), host.mouse_look.waiting(AnalogAxis::turn)});
}

const verdite::ui::Frame *interface_picture(int width, int height) {
    const ProfileScope scope(ProfileSpot::interface);
    return interface_frame(width, height);
}

// Draws and shows the picture of this number, as at now.
void draw_and_show(std::uint64_t number, std::uint64_t now) {
    const ProfileScope scope(ProfileSpot::present);
    int width = 0, height = 0;
    SDL_GetWindowSizeInPixels(host.window, &width, &height);
    const verdite::ui::Frame *interface = interface_picture(width, height);
    renderer_note_next_present({number, profiler_recording()});
    renderer_present(now, pending_look(), width, height, interface);
    profiler_note_waited(renderer_take_waited_ns());
}

void present_now() {
    if (!host.window)
        return;
    const std::uint64_t now = host_clock_ns();
    draw_and_show(++host.pictures_shown, now);
    host.picture_shown_ns = now;
    host.picture_new = false;
    host.frames.frame_shown(now, frame_period_ns());
    flash_recorder_shown({host.pictures_shown, now, host.pictures_given, host.picture_given_ns});
    capture_shown_picture();
    profiler_note_gpu(renderer_take_pass_times());
    profiler_picture_shown(host.pictures_shown); // last: the frame's time ends here
}

// Something of the interface shows: its own pace, whatever pictures the game gives.
void present_interface() {
    const Uint64 now = SDL_GetTicksNS();
    if (!interface_shown() || now - host.interface_shown_ns < paused_poll_interval_ns)
        return;
    host.interface_shown_ns = now;
    present_now();
}

// Turbo's wait: the clock goes to target at once, by the pictures due before it.
void jump_to_ns(std::uint64_t target) {
    while (frames_wanted() && host.frames.due_ns() < target) {
        host.turbo_clock_ns = std::max(host.turbo_clock_ns, host.frames.due_ns());
        present_now();
    }
    host.turbo_clock_ns = std::max(host.turbo_clock_ns, target);
}

void wait_until_ns(std::uint64_t target) {
    for (;;) {
        host_poll();
        if (host.turbo) { // asked after the poll, which can switch it
            jump_to_ns(target);
            return;
        }
        const auto now = host_clock_ns();
        if (now >= target)
            return;
        std::uint64_t until = target;
        if (frames_wanted()) {
            if (now >= host.frames.due_ns()) {
                present_now();
                continue;
            }
            until = std::min(until, host.frames.due_ns());
        } else {
            present_interface();
        }
        platform_yield(std::min<Uint64>(until - now, maximum_wait_slice_ns));
    }
}
ScreenShader screen_shader(const DisplayOptions &display) {
    if (display.crt)
        return ScreenShader::Crt;
    // 240 lines evenly over the window.
    return display.downsample ? ScreenShader::SharpBilinear : ScreenShader::None;
}

FogMode fog_mode(FogMeasure measure) {
    switch (measure) {
    case FogMeasure::corners: return FogMode::Corners;
    case FogMeasure::depth: return FogMode::Depth;
    case FogMeasure::distance: return FogMode::Distance;
    }
    return FogMode::Corners;
}

PictureOptions picture_options(const Settings &settings) {
    const DisplayOptions &display = settings.display;
    const GraphicsOptions &graphics = settings.graphics;
    PictureOptions out;
    out.smoothing = draws_between_updates();
    out.true_color = display.true_color;
    out.subpixel = graphics.subpixel;
    out.depth_buffer = graphics.depth_buffer;
    out.mipmaps = graphics.mipmaps;
    out.anisotropy = graphics.anisotropy;
    out.pixel_lighting = graphics.pixel_lighting;
    out.fog = fog_mode(graphics.fog);
    out.waves = graphics.waves;
    out.reflections = graphics.reflections;
    out.murk = graphics.murk;
    out.enhanced_depth = graphics.enhancement_distance * map_tile_side;
    if (graphics.ambient_occlusion != AmbientOcclusion::off) {
        out.ambient_occlusion = 1;
        out.occlusion_quality = graphics.ambient_occlusion == AmbientOcclusion::low      ? OcclusionQuality::Low
                                : graphics.ambient_occlusion == AmbientOcclusion::medium ? OcclusionQuality::Medium
                                                                                         : OcclusionQuality::High;
    }
    out.supersample = display.downsample ? display.resolution_scale : 1;
    out.screen_shader = screen_shader(display);
    // Pacing uses the absolute clock, not a second wait for the display.
    out.vsync = false;
    return out;
}

DrawingOptions drawing_options(const Settings &settings) {
    const GraphicsOptions &graphics = settings.graphics;
    DrawingOptions out;
    out.perspective = graphics.perspective;
    out.blend_tiles = graphics.even_fog;
    out.waves = graphics.waves;
    out.reflections = graphics.reflections;
    out.tell_water = graphics.waves || graphics.reflections || graphics.murk;
    out.effect_lights = graphics.glowing_spells && graphics.pixel_lighting;
    out.subpixel = graphics.subpixel;
    out.between_updates = draws_between_updates();
    out.in_world = out.between_updates || graphics.perspective || graphics.subpixel || graphics.pixel_lighting || graphics.mipmaps || out.tell_water ||
                   graphics.fog != FogMeasure::corners || graphics.ambient_occlusion != AmbientOcclusion::off;
    out.dither = settings.display.dither;
    return out;
}

// The picture as the options ask for it: its size, and how it is drawn.
void apply_picture_options(const Settings &settings) {
    const DisplayOptions &display = settings.display;
    host.frame_rate = display.frame_rate;
    flash_recorder_set_rate(display.frame_rate);
    if (!renderer_set_target(render_width + 2 * display.margin_columns, display.resolution_scale))
        std::fprintf(stderr, "kf2: no render target at %dx with %d columns a side: kept as it was\n",
                     display.resolution_scale, display.margin_columns);
    renderer_set_options(picture_options(settings));
    drawing_set_options(drawing_options(settings));
    host.render_distance = settings.graphics.render_distance;
    host.hides_by_depth = settings.graphics.perspective && settings.graphics.depth_buffer;
}

// The window and what draws in it. KF_RENDERER=null draws nothing, for runs only the game's state matters in.
bool start_renderer(const char *title, const std::string &user_folder) {
    const char *asked = std::getenv("KF_RENDERER");
    const bool draws = !asked || std::string_view{asked} != "null";
    host.window = SDL_CreateWindow(title, 960, 720, SDL_WINDOW_RESIZABLE | (draws ? SDL_WINDOW_VULKAN : 0));
    if (!host.window) {
        std::fprintf(stderr, "%s\n", SDL_GetError());
        return false;
    }
    if (!draws)
        return renderer_start(make_null_backend());
    BackendStart started = make_vulkan_backend(
        host.window, user_folder.empty() ? std::filesystem::path{} : std::filesystem::path{user_folder} / "vulkan-pipelines.bin");
    if (started.backend && renderer_start(std::move(started.backend)))
        return true;
    std::fprintf(stderr, "%s\n", started.error.empty() ? "Vulkan: cannot draw" : started.error.c_str());
    return false;
}
} // namespace

bool host_start(const char *title, const std::string &user_folder) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_AUDIO)) {
        std::fprintf(stderr, "%s\n", SDL_GetError());
        return false;
    }
    if (!start_renderer(title, user_folder)) {
        host_shutdown();
        return false;
    }
    apply_picture_options(settings());
    profiler_start(user_folder);
    flash_recorder_start(user_folder);
    host.mouse_look.set_options(settings().mouse);
    host.bound = {settings().keys, settings().buttons, settings().map_key, settings().mouse.enabled};
    bind_inputs();
    choose_gamepad(settings().gamepad);
    interface_start(host.window);
    host.epoch = SDL_GetTicksNS();
    host.focused = true;
    host.covers_screen_by_ms = SDL_GetTicks() + first_focus_within_ms;
    if (!sound_start()) {
        host_shutdown();
        return false;
    }
    return true;
}

void host_set_icon(const CardIcon &icon) {
    if (host.window)
        window_icon_show(host.window, icon);
}

void host_apply_settings(const Settings &wanted) {
    if (!host.window)
        return;
    const DisplayOptions &display = wanted.display;
    apply_picture_options(wanted);
    host.mouse_look.set_options(wanted.mouse);
    if (BoundInputs inputs{wanted.keys, wanted.buttons, wanted.map_key, wanted.mouse.enabled}; inputs != host.bound) {
        host.bound = std::move(inputs);
        clear_held_input();
        bind_inputs();
    }
    if (wanted.gamepad != host.gamepad_model)
        choose_gamepad(wanted.gamepad);
    if (!host.covers_screen_by_ms)
        apply_window_mode(display);
    if (host.covered) {
        host.change_shown_by_ms = SDL_GetTicks() + change_shown_within_ms;
        // In a menu the first is the world drawn again for behind it (settings shown behind an open menu).
        host.change_pictures_left = player_steering() ? 1 : 3;
    }
}

void host_toggle_fullscreen() {
    const bool fullscreen = !settings().display.fullscreen;
    if (const auto problem = settings_change([fullscreen](Settings &s) { s.display.fullscreen = fullscreen; }))
        std::fprintf(stderr, "kf2: fullscreen was not saved: %s\n", problem->c_str());
}

MenuPointer &host_menu_pointer() { return host.menu_pointer; }

PreviewDrag &host_preview_drag() { return host.preview_drag; }

void host_point(float x, float y) {
    const auto picture = shown_picture();
    if (!picture)
        return;
    const PicturePoint at = window_from_picture(picture->shape, picture->rect, {x, y});
    host_point_window(at.x, at.y);
}

void host_point_window(float x_px, float y_px) {
    const float density = SDL_GetWindowPixelDensity(host.window);
    if (density <= 0)
        return;
    SDL_Event event{};
    event.type = SDL_EVENT_MOUSE_MOTION;
    event.motion.windowID = SDL_GetWindowID(host.window);
    event.motion.x = x_px / density;
    event.motion.y = y_px / density;
    if (!SDL_PushEvent(&event))
        std::fprintf(stderr, "kf2: the mouse did not move: %s\n", SDL_GetError());
}

HostWindow host_window() {
    HostWindow now{};
    if (!host.window)
        return now;
    const SDL_WindowFlags flags = SDL_GetWindowFlags(host.window);
    now.fullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0;
    now.borderless = now.fullscreen && !SDL_GetWindowFullscreenMode(host.window);
    if (!SDL_GetWindowSizeInPixels(host.window, &now.width, &now.height))
        std::fprintf(stderr, "kf2: the window's size: %s\n", SDL_GetError());
    return now;
}

void host_shutdown() {
    area_map_stop();
    sound_shutdown();
    interface_stop();
    update_check_stop();
    if (host.gamepad)
        close_gamepad();
    profiler_stop();
    flash_recorder_stop();
    renderer_stop();
    if (host.window)
        SDL_DestroyWindow(host.window);
    host = {};
    SDL_Quit();
}

[[noreturn]] void host_fail(const char *message) {
    std::fprintf(stderr, "%s\n", message);
    std::fflush(stderr);
    if (host.window)
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "King's Field II", message, host.window);
    host_shutdown();
    std::exit(1);
}

namespace {
// The mouse is the view while the player is being steered, and the hand while
// an item is held up; menus, loading and
// a lost focus let it go.
void update_mouse_capture() {
    // The game's menu, once closed, takes the pointer back as well.
    host.pointer_let_go = host.pointer_let_go && player_steering();
    const bool wanted = host.mouse_look.options().enabled && host.focused && !host.turbo && !host.pointer_let_go &&
                        interface_claim() == InputClaim::none &&
                        (player_steering() || host.mouse_for_item);
    if (wanted == host.mouse_captured)
        return;
    if (!SDL_SetWindowRelativeMouseMode(host.window, wanted))
        return; // no pointer to capture (a headless run): mouse look stays off
    host.mouse_captured = wanted;
    host.mouse_look.clear();
    host.look_lead.clear();
    if (!wanted) {
        input_button(&host.input, {InputDevice::mouse, SDL_BUTTON_LEFT}, false);
        input_button(&host.input, {InputDevice::mouse, SDL_BUTTON_RIGHT}, false);
        input_button(&host.input, {InputDevice::mouse, SDL_BUTTON_MIDDLE}, false);
    }
}
// Holds the wheel's Up or Down press for this moment.
void update_menu_wheel() {
    if (host.mouse_captured || !in_menus())
        host.menu_wheel.clear();
    const auto held = host.menu_wheel.held(host_clock_ns());
    input_button(&host.input, {InputDevice::mouse, menu_wheel_up}, held == Action::pad_up);
    input_button(&host.input, {InputDevice::mouse, menu_wheel_down}, held == Action::pad_down);
}
} // namespace

namespace {
void process_events() {
    const ProfileScope scope(ProfileSpot::events);
    SDL_Event event;
    while (SDL_PollEvent(&event))
        process_event(event);
}

void poll_flash_recorder() {
    const ProfileScope scope(ProfileSpot::recorder);
    flash_recorder_poll();
}
} // namespace

void host_poll() {
    for (;;) {
        process_events();
        apply_first_window_mode();
        sound_poll();
        agent_poll();
        interface_poll();
        fuzz_poll();
        save_states_poll();
        poll_flash_recorder();
        update_pause();
        update_mouse_capture();
        update_menu_wheel();
        update_rumble();
        // Under turbo nothing waits for focus: the run is not a person's.
        if (!host.paused || (host.turbo && interface_claim() != InputClaim::all))
            return;
        present_interface();
        platform_yield(paused_poll_interval_ns);
    }
}

std::uint64_t host_clock_ns() {
    if (host.turbo)
        return host.turbo_clock_ns;
    const auto now = host.paused ? host.pause_start : SDL_GetTicksNS();
    return now - host.epoch - host.paused_ns;
}

std::uint64_t host_clock_tick() {
    const auto elapsed = host_clock_ns();
    return elapsed / ns_per_second * clock_ticks_per_second +
           elapsed % ns_per_second * clock_ticks_per_second / ns_per_second;
}

void host_wait_until_tick(std::uint64_t deadline) {
    const auto target = deadline / clock_ticks_per_second * ns_per_second +
        (deadline % clock_ticks_per_second * ns_per_second + clock_ticks_per_second - 1) / clock_ticks_per_second;
    wait_until_ns(target);
}

void host_wait_until_ns(std::uint64_t target_ns) { wait_until_ns(target_ns); }

void host_idle_ns(std::uint64_t idle_ns) { wait_until_ns(host_clock_ns() + idle_ns); }

void host_set_turbo(bool turbo) {
    if (turbo == host.turbo)
        return;
    // The clock goes on from where it is.
    const std::uint64_t clock = host_clock_ns();
    host.turbo = turbo;
    if (turbo)
        host.turbo_clock_ns = clock;
    else
        host.epoch += host_clock_ns() - clock; // back by what turbo was ahead, unsigned
}

bool host_turbo() { return host.turbo; }

void host_mouse_motion(float dx, float dy) { host.mouse_look.add_motion(dx, dy); }

void host_set_mouse_for_item(bool held) {
    host.mouse_for_item = held;
    host.mouse_look.clear();
}

MouseTurn host_take_mouse_turn() {
    // The look's signs are the game's: left and down.
    return {static_cast<float>(-host.mouse_look.velocity(AnalogAxis::turn).value_or(0)),
            static_cast<float>(host.mouse_look.velocity(AnalogAxis::pitch).value_or(0))};
}
void host_drop_mouse_motion() {
    host.mouse_look.clear();
    host.look_lead.clear();
}

void host_wait_frame() {
    host_wait_until_tick(host_clock_tick() + 1);
}

namespace {
bool player_steering() {
    return host.player_steered_ns != 0 && host_clock_ns() - host.player_steered_ns < player_steering_lapse_ns;
}

// Full before the end of the stick's travel, as on main: many pads never report
// their corners or their very edge.
float stick_axis(SDL_GamepadAxis axis) {
    constexpr float gain = 1.3f;
    if (!host.gamepad || !host.focused)
        return 0.0f;
    return std::clamp(SDL_GetGamepadAxis(host.gamepad, axis) * gain / stick_full_scale, -1.0f, 1.0f);
}

RawSticks read_sticks() {
    if (const auto held = agent_sticks())
        return *held;
    return {stick_axis(SDL_GAMEPAD_AXIS_LEFTX), stick_axis(SDL_GAMEPAD_AXIS_LEFTY),
            stick_axis(SDL_GAMEPAD_AXIS_RIGHTX), stick_axis(SDL_GAMEPAD_AXIS_RIGHTY)};
}

// The left stick as the D-pad, for menus, or for play with the sticks off.
u32 left_stick_as_dpad() {
    if (!host.gamepad || !host.focused || (analog_has_left_stick() && player_steering()))
        return 0;
    const Sint16 x = SDL_GetGamepadAxis(host.gamepad, SDL_GAMEPAD_AXIS_LEFTX);
    const Sint16 y = SDL_GetGamepadAxis(host.gamepad, SDL_GAMEPAD_AXIS_LEFTY);
    u32 buttons = 0;
    if (y < -gamepad_axis_deadzone) buttons |= 1u << 12;
    if (y > gamepad_axis_deadzone) buttons |= 1u << 14;
    if (x < -gamepad_axis_deadzone) buttons |= 1u << 15;
    if (x > gamepad_axis_deadzone) buttons |= 1u << 13;
    return buttons;
}
} // namespace

RawSticks host_read_sticks() { return read_sticks(); }
bool host_mouse_captured() { return host.mouse_captured; }

std::vector<GamepadDevice> host_gamepads() {
    std::vector<GamepadDevice> devices;
    for (const SDL_JoystickID id : gamepad_ids()) {
        const char *name = SDL_GetGamepadNameForID(id);
        devices.push_back({gamepad_model(id), name ? name : "Gamepad"});
    }
    return devices;
}

bool host_key_down(u32 key) {
    return key != SDLK_UNKNOWN && std::find(host.pressed_keys.begin(), host.pressed_keys.end(), key) != host.pressed_keys.end();
}

bool host_pad_button_down(int button) {
    return host.gamepad && host.focused && SDL_GetGamepadButton(host.gamepad, static_cast<SDL_GamepadButton>(button));
}

GyroTurn host_take_gyro() { return host.gyro.take(host_clock_ns()); }

u32 host_read_pad() {
    host_poll();
    const u32 actions = host.input.pending.held;
    host.input.pending.pressed = host.input.pending.released = 0;
    return pad_bits(actions) | left_stick_as_dpad();
}

std::uint64_t host_pictures_shown() { return host.pictures_shown; }

bool host_draws_between_updates() { return draws_between_updates(); }

void host_submit(const GameFrame &frame) {
    const ProfileScope scope(ProfileSpot::submit);
    GameFrame seen = frame;
    seen.look_applied = host.look_lead.drawn(frame.camera);
    ++host.pictures_given;
    host.picture_given_ns = host_clock_ns();
    renderer_submit(seen, host.picture_given_ns);
    profiler_note_waited(renderer_take_waited_ns());
    host.world_shown = frame.camera.has_value();
    host.picture_new = true;
    if (--host.change_pictures_left <= 0)
        host.change_shown_by_ms = host.change_pictures_left = 0;
}

void host_present() {
    constexpr std::uint64_t kept_up_ns = 100 * ns_per_millisecond; // a window uncovered shows it again
    if (!frames_wanted() && (host.picture_new || host_clock_ns() - host.picture_shown_ns >= kept_up_ns))
        present_now();
}

namespace {
bool write_ppm(const Image &image, const char *path) {
    std::FILE *file = std::fopen(path, "wb");
    if (!file)
        return false;
    std::fprintf(file, "P6\n%u %u\n255\n", image.width, image.height);
    std::size_t written = 0;
    for (std::size_t i = 0; i < image.rgba.size(); i += 4)
        written += std::fwrite(&image.rgba[i], 1, 3, file);
    return std::fclose(file) == 0 && written == image.rgba.size() / 4 * 3;
}
} // namespace

bool host_write_picture(const char *path) {
    const std::optional<Image> picture = renderer_capture();
    return picture && write_ppm(*picture, path);
}

bool host_write_window(const char *path) {
    renderer_copy_next_present();
    present_now();
    const std::optional<Image> window = renderer_take_window_copy();
    return window && write_ppm(*window, path);
}
} // namespace kf

// Game thread: GAME's player update, once per axis per update.
extern "C" int kf_hook_player_axis(enum KfPlayerAxis axis, int limit, int step, int *velocity) {
    using namespace kf;
    host.player_steered_ns = std::max<std::uint64_t>(host_clock_ns(), 1);
    constexpr AnalogAxis axes[] = {AnalogAxis::forward, AnalogAxis::strafe, AnalogAxis::turn, AnalogAxis::pitch};
    if (axis < KF_PLAYER_AXIS_FORWARD || axis > KF_PLAYER_AXIS_PITCH)
        return 0;
    // The turn is asked first each update: the gyro's turn is split then.
    if (axis == KF_PLAYER_AXIS_TURN) {
        const MouseLookOptions &look = host.mouse_look.options();
        const std::uint64_t now_ns = host_clock_ns();
        analog_look_update(read_sticks(), static_cast<float>(now_ns - host.look_updated_ns) / static_cast<float>(ns_per_second));
        host.look_updated_ns = now_ns;
        host.gyro_aim.begin_update(host_take_gyro(), look.gyro_aim && kf_game_bow_drawn(), look.invert_pitch);
    }
    const s32 aimed = axis == KF_PLAYER_AXIS_TURN    ? host.gyro_aim.turn_share()
                      : axis == KF_PLAYER_AXIS_PITCH ? host.gyro_aim.pitch_share()
                                                     : 0;
    if (const auto looked = host.mouse_look.velocity(axes[axis])) {
        host.look_lead.taken(axis == KF_PLAYER_AXIS_TURN ? LookTurn{0, *looked} : LookTurn{*looked, 0});
        *velocity = *looked + aimed;
        return 1;
    }
    const auto steered = analog_velocity(axes[axis], static_cast<s32>(*velocity),
                                         {static_cast<s32>(limit), static_cast<s32>(step)}, read_sticks());
    if (!steered && aimed == 0)
        return 0;
    *velocity = steered.value_or(0) + aimed;
    return 1;
}

// Game thread: GAME's full-screen overlays.
extern "C" int kf_hook_picture_margin(void) { return kf::renderer_extra_columns(); }

using namespace kf;

extern "C" void kf_hook_find_far_cells(const KfFarView *view) {
    area_map_world_viewed(*view);
    constexpr float half_width = 160;
    static_assert(FarCells::window_side == KF_VIEW_WINDOW_SIDE);
    const ViewCone cone{view->eye_x,      view->eye_z,     view->forward_x, view->forward_z,
                        view->near_depth, view->far_depth, view->near_half, view->far_half};
    const float half_picture = half_width + static_cast<float>(renderer_extra_columns());
    FarView wanted{half_picture / half_width, host.render_distance, draws_between_updates()};
    // Without the depth buffer the walls would not hide them in the view itself.
    if (host.hides_by_depth && drawing_mirror_height()) {
        constexpr float projection_distance = 200, half_height = render_height / 2.0f;
        wanted.mirror_slope = mirror_slope_for(view->pitch_sine, half_picture / projection_distance, half_height / projection_distance);
    }
    using Masks = std::span<const u8, FarCells::window_side * FarCells::window_side>;
    host.far_cells.find(cone, wanted, {Masks(view->window, Masks::extent), view->window_x, view->window_z}, view->eye_layer,
                        [view](int x, int z) {
                            const int layers = view->layers(x, z);
                            return CellLayers{static_cast<u8>(layers & FarCells::both_layers), (layers & KF_CELL_SEE_THROUGH) != 0};
                        });
}

static int cell_of(const CellSet &set, int index, int *x, int *z) {
    const auto cells = set.cells();
    if (index < 0 || static_cast<std::size_t>(index) >= cells.size())
        return 0;
    const FarCell &cell = cells[static_cast<std::size_t>(index)];
    *x = cell.x;
    *z = cell.z;
    return cell.mask;
}

extern "C" int kf_hook_far_cell(int index, int *x, int *z) { return cell_of(host.far_cells.shown(), index, x, z); }
extern "C" int kf_hook_turned_cell(int index, int *x, int *z) { return cell_of(host.far_cells.turned(), index, x, z); }

extern "C" unsigned char kf_hook_far_cell_mask(int x, int z, int radius) { return host.far_cells.shown().mask_around(x, z, radius); }
extern "C" unsigned char kf_hook_turned_cell_mask(int x, int z, int radius) {
    return host.far_cells.turned().mask_around(x, z, radius);
}

extern "C" int kf_hook_far_depth(int depth) {
    constexpr int last_but_one = 0x2000 - 2;
    return host.render_distance > kf::FarCells::game_far_cells ? std::min(depth, last_but_one) : depth;
}
