#ifndef KF_INTERFACE_WINDOW_H
#define KF_INTERFACE_WINDOW_H

// One window of the interface (kf/platform/interface.h), and where they are
// all listed. A new window is a class here and two entries in windows.cpp: its
// maker, and the key that opens it. Game thread.

#include <kf/platform/interface.h>

#include <verdite/ui.h>

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kf {
class InterfaceWindow {
public:
    InterfaceWindow() = default;
    virtual ~InterfaceWindow() = default;
    InterfaceWindow(const InterfaceWindow &) = delete;
    InterfaceWindow &operator=(const InterfaceWindow &) = delete;

    virtual std::string_view name() const = 0;
    // Whether its feature is on: its key does nothing while it is not.
    virtual bool available() const { return true; }
    // Its document (port/src/interface/res/), shown while it is open; none: it draws on the canvases.
    virtual std::string_view document() const { return {}; }
    virtual InputClaim claim() const = 0; // while it is open
    // An SDL_GamepadButton that opens and closes it, or -1.
    virtual int pad_button() const { return -1; }
    // Whether it opens by itself as the game starts.
    virtual bool opens_at_start() const { return false; }

    // Asked now and then while no window is open.
    virtual bool wants_to_open() { return false; }

    bool is_open() const { return open_; }
    void open();
    void close();

    // While it is open:
    // Every event first, before the document and the keys that open windows: true when it was waited for.
    virtual bool capture(const SDL_Event &) { return false; }
    virtual void input(const SDL_Event &) {}                 // a key or pad event no field took; with InputClaim::all
    virtual void action(const verdite::ui::Action &) {}      // a press in its document
    virtual void frame(verdite::ui::Screen &screen) = 0;     // before each drawing: writes its document or a canvas
    virtual std::string showing() const { return {}; }       // for the agent

protected:
    virtual void opened() {}
    virtual void closed() {}

private:
    bool open_ = false;
};

// A text drawn on a canvas, in the player's language; the documents' are said as they are written.
std::string interface_said(std::string_view english);

// Every window, in the order they are asked and drawn: the later over the earlier.
std::vector<std::unique_ptr<InterfaceWindow>> make_interface_windows();

struct WindowKey {
    SDL_Scancode key;
    bool shift;
    std::string_view window;
};
std::span<const WindowKey> interface_window_keys();
} // namespace kf

#endif // KF_INTERFACE_WINDOW_H
