// The interface's one screen, its windows and its notices (kf/platform/interface.h).
#include "notices.h"
#include "theme.h"
#include "window.h"
#include "words.h"

#include <kf/platform/settings.h>

#include <verdite/ui.h>
#include <verdite/ui_sdl.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <ranges>
#include <set>

// cmake/ui_assets.cmake: libverdite's fonts and port/src/interface/res/, carried in the binary.
std::span<const verdite::ui::Asset> kf2_ui_assets();

namespace kf {
namespace {
// The faces the style sheet names: the text and the pads' glyphs.
constexpr std::array<verdite::ui::FontFace, 5> font_faces = {{
    {"fonts/Cabin-Regular.ttf", "Cabin"},
    {"fonts/Cabin-Bold.ttf", "Cabin", true},
    {"fonts/kenney_input_xbox_series.ttf", "pad-xbox"},
    {"fonts/kenney_input_playstation_series.ttf", "pad-playstation"},
    {"fonts/kenney_input_nintendo_switch.ttf", "pad-nintendo"},
}};

struct FramePoint {
    float x, y;
};

struct Shell {
    explicit Shell(SDL_Window *shown_in) : window(shown_in) {}
    SDL_Window *window;
    verdite::ui::SdlScreenHost host{"kf2: interface:"};
    std::unique_ptr<verdite::ui::Screen> screen; // made with the first thing shown
    bool failed = false;                         // it could not be: not tried again
    FramePoint pointer{0, 0};                    // where the mouse last was
    bool typing = false;                         // the platform's text input is on for a field
    Notices notices;
    std::vector<std::unique_ptr<InterfaceWindow>> windows = make_interface_windows();
    std::set<std::string_view> documents_shown;
    Theme theme;                                 // the screen's now
    InterfaceLanguage language = InterfaceLanguage::english; // the words' now
    std::unique_ptr<const Words> words;          // none in English
    int pictures = 0; // since counted_since_ms, for the frame rate
    Uint64 counted_since_ms = 0;
    double frame_rate = 0;
};
std::unique_ptr<Shell> shell;

InterfaceWindow *window_named(std::string_view name) {
    for (const auto &window : shell->windows)
        if (window->name() == name)
            return window.get();
    return nullptr;
}

bool any_open() {
    return std::ranges::any_of(shell->windows, [](const auto &window) { return window->is_open(); });
}

// The window that has every input: the topmost of those that claim it.
InterfaceWindow *input_taker() {
    for (const auto &window : std::views::reverse(shell->windows))
        if (window->is_open() && window->claim() == InputClaim::all)
            return window.get();
    return nullptr;
}

verdite::ui::Screen *screen() {
    if (shell->screen || shell->failed)
        return shell->screen.get();
    verdite::ui::ScreenSetup setup;
    setup.host = &shell->host;
    setup.assets = kf2_ui_assets();
    setup.fonts = font_faces;
    shell->screen = verdite::ui::Screen::open(setup);
    shell->failed = !shell->screen;
    if (shell->failed)
        std::fprintf(stderr, "kf2: the interface did not start: the game runs without it\n");
    return shell->screen.get();
}

// A colour of the port's own palette, in the theme.
verdite::ui::Colour themed(u32 rgb, float alpha = 1) {
    const u32 now = themed_colour(rgb, shell->theme);
    const auto part = [now](u32 shift) { return static_cast<float>((now >> shift) & 0xFFu) / 255.0f; };
    return {part(16), part(8), part(0), alpha};
}

void follow_theme(verdite::ui::Screen &on) {
    const Theme wanted{settings().interface.accent, settings().interface.background};
    if (wanted == shell->theme)
        return;
    shell->theme = wanted;
    on.restyle([wanted](std::string_view rcss) { return themed_sheet(rcss, wanted); });
}

std::unique_ptr<const Words> words_in(InterfaceLanguage language) {
    if (language == InterfaceLanguage::english)
        return nullptr;
    const auto assets = kf2_ui_assets();
    const auto table = std::ranges::find(assets, "words.txt", &verdite::ui::Asset::path);
    if (table == assets.end())
        return nullptr;
    const std::string_view text(reinterpret_cast<const char *>(table->bytes.data()), table->bytes.size());
    return std::make_unique<const Words>(text, language);
}

// The documents are let go, to be written again in the new language.
void follow_language(verdite::ui::Screen &on) {
    if (shell->language == settings().interface.language)
        return;
    shell->language = settings().interface.language;
    shell->words = words_in(shell->language);
    on.translate([](std::string_view text) { return shell->words ? shell->words->said(text) : std::nullopt; });
    for (const auto &window : shell->windows)
        on.unload(window->document());
    shell->documents_shown.clear();
}

// A dp in pixels: the largest window (style.rcss: 1200 x 760 dp) with a margin
// fits the frame, times the player's scale.
float px_per_dp(int width_px, int height_px) {
    constexpr float fit_width_dp = 1260, fit_height_dp = 800, least = 0.4f;
    const float fit = std::min(static_cast<float>(width_px) / fit_width_dp, static_cast<float>(height_px) / fit_height_dp);
    return std::max(fit, least) * settings().interface.scale;
}

// SDL's pointer events are in the window's points, the screen in its pixels.
FramePoint frame_point(float x, float y) {
    const float density = SDL_GetWindowPixelDensity(shell->window);
    return density > 0 ? FramePoint{x * density, y * density} : FramePoint{x, y};
}

// The pointer over a document: true when a document has it.
bool pointer_event(const SDL_Event &event, verdite::ui::Screen &on) {
    switch (event.type) {
    case SDL_EVENT_MOUSE_MOTION: {
        shell->pointer = frame_point(event.motion.x, event.motion.y);
        on.pointer_move(shell->pointer.x, shell->pointer.y);
        return on.pointer_over_document();
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP: {
        const bool over = on.pointer_over_document();
        if (event.button.button != SDL_BUTTON_LEFT)
            return over;
        if (event.button.down)
            on.pointer_down(shell->pointer.x, shell->pointer.y);
        else
            on.pointer_up(shell->pointer.x, shell->pointer.y);
        return over && event.button.down; // a button let go is always the game's to hear too
    }
    case SDL_EVENT_MOUSE_WHEEL:
        if (!on.pointer_over_document())
            return false;
        on.wheel(-event.wheel.y);
        return true;
    case SDL_EVENT_WINDOW_MOUSE_LEAVE:
        on.pointer_leave();
        return false;
    default:
        return false;
    }
}

// Keys and text while a field has the keyboard.
bool typing_event(const SDL_Event &event, verdite::ui::Screen &on) {
    if (!on.wants_text())
        return false;
    if (event.type == SDL_EVENT_TEXT_INPUT) {
        on.text_input(event.text.text);
        return true;
    }
    if (event.type == SDL_EVENT_KEY_DOWN) {
        if (const auto key = verdite::ui::sdl_text_key(event.key))
            on.key(*key, (event.key.mod & SDL_KMOD_SHIFT) != 0 ? verdite::ui::KeyMods::Shift : verdite::ui::KeyMods::None);
        return true;
    }
    return event.type == SDL_EVENT_TEXT_EDITING;
}

// The platform's text input, on while a field has the keyboard.
void follow_typing(bool wanted) {
    if (wanted == shell->typing)
        return;
    shell->typing = wanted;
    if (!(wanted ? SDL_StartTextInput(shell->window) : SDL_StopTextInput(shell->window)))
        std::fprintf(stderr, "kf2: text input: %s\n", SDL_GetError());
}

void toggle(InterfaceWindow &window) {
    if (window.is_open())
        window.close();
    else if (window.available())
        window.open();
}

// The key or pad button that opens or closes a window. While one window has
// every input, only its own.
bool opening_event(const SDL_Event &event) {
    const InterfaceWindow *taker = input_taker();
    if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
        const bool shift = (event.key.mod & SDL_KMOD_SHIFT) != 0;
        for (const WindowKey &key : interface_window_keys()) {
            if (key.key != event.key.scancode || key.shift != shift)
                continue;
            InterfaceWindow *window = window_named(key.window);
            if (!window || !(window->is_open() || window->available()) || (taker && taker != window))
                return false;
            toggle(*window);
            return true;
        }
    }
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN)
        for (const auto &window : shell->windows)
            if (window->pad_button() == event.gbutton.button && (window->is_open() || window->available()) &&
                (!taker || taker == window.get())) {
                toggle(*window);
                return true;
            }
    return false;
}

// The host's own keys: F11 covers the screen, F8 is the flash recorder's.
bool host_key_event(const SDL_Event &event) {
    if (event.type != SDL_EVENT_KEY_DOWN && event.type != SDL_EVENT_KEY_UP)
        return false;
    return event.key.scancode == SDL_SCANCODE_F11 || event.key.scancode == SDL_SCANCODE_F8;
}

// Whether a window was waiting for this event: only the one that has every input, if one has.
bool captured(const SDL_Event &event) {
    if (InterfaceWindow *taker = input_taker())
        return taker->capture(event);
    return std::ranges::any_of(shell->windows,
                               [&event](const auto &window) { return window->is_open() && window->capture(event); });
}

bool is_input(Uint32 type) {
    return (type >= SDL_EVENT_KEY_DOWN && type <= SDL_EVENT_TEXT_INPUT) ||
           (type >= SDL_EVENT_MOUSE_MOTION && type <= SDL_EVENT_MOUSE_WHEEL) ||
           (type >= SDL_EVENT_GAMEPAD_AXIS_MOTION && type <= SDL_EVENT_GAMEPAD_BUTTON_UP) ||
           type == SDL_EVENT_GAMEPAD_SENSOR_UPDATE;
}

// Every window's document shown or hidden as the window is.
void show_documents(verdite::ui::Screen &on) {
    for (const auto &window : shell->windows) {
        const std::string_view name = window->document();
        const bool shown = shell->documents_shown.contains(name);
        if (name.empty() || shown == window->is_open())
            continue;
        verdite::ui::Document *page = on.load(name);
        if (!page)
            continue;
        if (shown) {
            page->hide();
            shell->documents_shown.erase(name);
        } else {
            page->show();
            shell->documents_shown.insert(name);
        }
    }
}

void give_actions(verdite::ui::Screen &on) {
    while (const std::optional<verdite::ui::Action> action = on.take_action())
        for (const auto &window : shell->windows)
            if (window->is_open() && window->document() == action->document)
                window->action(*action);
}

// main's toasts: 330 wide, a bar of the accent down the left.
void draw_notices(verdite::ui::Screen &on, int width_px) {
    using verdite::ui::Colour;
    constexpr float width_dp = 330, margin_dp = 12, gap_dp = 8, pad_dp = 10, bar_dp = 3, text_dp = 16;
    const Colour ground = themed(0x10121E, 0.96f), accent = themed(0xE8CC8A), words = themed(0xE6E0CC);
    const float dp = on.px_per_dp();
    verdite::ui::Canvas &canvas = on.canvas(verdite::ui::Layer::Front);
    float top = margin_dp * dp;
    for (const Notices::Shown &notice : shell->notices.at(SDL_GetTicks())) {
        const float width = std::min(width_dp * dp, static_cast<float>(width_px) - 2 * margin_dp * dp);
        const auto lines = canvas.wrap(interface_said(notice.text), width - (2 * pad_dp + bar_dp) * dp, text_dp * dp);
        const float line_height = canvas.text_size("X", text_dp * dp).y;
        const float height = line_height * static_cast<float>(lines.size()) + 2 * pad_dp * dp;
        const float away = (1.0f - notice.in_place) * (width + 2 * margin_dp * dp);
        const float left = static_cast<float>(width_px) - margin_dp * dp - width + away;
        canvas.rect({left, top, width, height}, ground, verdite::ui::Fill::Solid);
        canvas.rect({left, top, bar_dp * dp, height}, accent, verdite::ui::Fill::Solid);
        for (std::size_t i = 0; i < lines.size(); ++i)
            canvas.text({left + (bar_dp + pad_dp) * dp, top + pad_dp * dp + line_height * static_cast<float>(i)},
                        lines[i], words, text_dp * dp);
        top += height + gap_dp * dp;
    }
}

// Pictures shown over the last half second, as a rate.
void draw_frame_rate(verdite::ui::Screen &on) {
    constexpr Uint64 over_ms = 500;
    const Uint64 now_ms = SDL_GetTicks();
    ++shell->pictures;
    if (const Uint64 passed_ms = now_ms - shell->counted_since_ms; passed_ms >= over_ms) {
        shell->frame_rate = static_cast<double>(shell->pictures) * 1000.0 / static_cast<double>(passed_ms);
        shell->pictures = 0;
        shell->counted_since_ms = now_ms;
    }
    const float dp = on.px_per_dp();
    on.canvas(verdite::ui::Layer::Front)
        .text({12 * dp, 8 * dp}, std::to_string(std::lround(shell->frame_rate)) + " FPS", {0.90f, 0.88f, 0.80f, 1}, 16 * dp);
}

void take_scale_from_environment() {
    const char *asked = std::getenv("KF_UISCALE");
    if (!asked)
        return;
    char *end = nullptr;
    const float scale = std::strtof(asked, &end);
    if (end == asked || *end || !std::isfinite(scale)) {
        std::fprintf(stderr, "kf2: KF_UISCALE: not a number\n");
        return;
    }
    if (const auto problem = settings_change([scale](Settings &s) { s.interface.scale = std::clamp(scale, 0.5f, 3.0f); }))
        std::fprintf(stderr, "kf2: interface.scale was not saved: %s\n", problem->c_str());
}
} // namespace

void interface_start(SDL_Window *window) {
    shell = std::make_unique<Shell>(window);
    take_scale_from_environment();
    for (const auto &each : shell->windows)
        if (each->opens_at_start())
            each->open();
}

void interface_stop() { shell.reset(); }

void interface_poll() {
    if (!shell || shell->failed || any_open())
        return;
    const auto window = std::ranges::find_if(shell->windows, [](const auto &each) { return each->wants_to_open(); });
    if (window != shell->windows.end())
        (*window)->open();
}

bool interface_event(const SDL_Event &event) {
    if (!shell || shell->failed)
        return false;
    if (host_key_event(event)) // whatever is open
        return false;
    if (captured(event))
        return true;
    const bool open = any_open();
    if (open && shell->screen &&
        (pointer_event(event, *shell->screen) || typing_event(event, *shell->screen)))
        return true;
    if (opening_event(event))
        return true;
    InterfaceWindow *taker = input_taker();
    if (!taker || !is_input(event.type))
        return false;
    taker->input(event);
    return true;
}

InputClaim interface_claim() {
    if (!shell || shell->failed) // what cannot be seen keeps nothing from the game
        return InputClaim::none;
    InputClaim most = InputClaim::none;
    for (const auto &window : shell->windows)
        if (window->is_open())
            most = std::max(most, window->claim());
    return most;
}

bool interface_shown() { return shell && !shell->failed && (any_open() || !shell->notices.empty()); }

const verdite::ui::Frame *interface_frame(int width_px, int height_px) {
    if (!shell || width_px <= 0 || height_px <= 0)
        return nullptr;
    if (!interface_shown() && !settings().interface.show_fps) {
        follow_typing(false);
        return nullptr;
    }
    verdite::ui::Screen *on = screen();
    if (!on)
        return nullptr;
    on->resize(width_px, height_px, px_per_dp(width_px, height_px));
    follow_theme(*on);
    give_actions(*on);
    follow_language(*on);
    show_documents(*on);
    for (const auto &window : shell->windows)
        if (window->is_open())
            window->frame(*on);
    draw_notices(*on, width_px);
    if (settings().interface.show_fps)
        draw_frame_rate(*on);
    follow_typing(on->wants_text());
    return &on->draw();
}

std::string interface_said(std::string_view english) {
    if (shell && shell->words)
        if (auto said = shell->words->said(english))
            return *std::move(said);
    return std::string(english);
}

void interface_notice(std::string_view text) {
    if (shell)
        shell->notices.add(text, SDL_GetTicks());
}

bool interface_open(std::string_view name) {
    InterfaceWindow *window = shell ? window_named(name) : nullptr;
    if (!window || !(window->is_open() || window->available()))
        return false;
    window->open();
    return true;
}

bool interface_close(std::string_view name) {
    InterfaceWindow *window = shell ? window_named(name) : nullptr;
    if (!window)
        return false;
    window->close();
    return true;
}

std::vector<OpenWindow> interface_windows() {
    std::vector<OpenWindow> open;
    if (shell)
        for (const auto &window : shell->windows)
            if (window->is_open())
                open.push_back({std::string(window->name()), window->showing()});
    return open;
}
} // namespace kf
