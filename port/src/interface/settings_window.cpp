#include "settings_window.h"

#include "binding_capture.h"
#include "menu_input.h"
#include "settings_options.h"
#include "update_window.h"

#include <kf/platform/binding_rows.h>
#include <kf/platform/host.h>
#include <kf/platform/save_states.h>
#include <kf/platform/update_check.h>
#include <kf/text/lettering.h>

#include <verdite/option_menu.h>
#include <verdite/rml_text.h>
#include <verdite/ui_keycaps.h>

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_timer.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <memory>
#include <utility>

namespace kf {
namespace {
constexpr const char *document_name = "settings.rml";

constexpr std::array<std::pair<std::string_view, std::string_view>, 16> pad_control_labels = {{
    {"a", "A"},
    {"b", "B"},
    {"x", "X"},
    {"y", "Y"},
    {"dpup", "D-Up"},
    {"dpdown", "D-Down"},
    {"dpleft", "D-Left"},
    {"dpright", "D-Right"},
    {"leftshoulder", "Left bumper"},
    {"rightshoulder", "Right bumper"},
    {"lefttrigger", "Left trigger"},
    {"righttrigger", "Right trigger"},
    {"leftstick", "Left stick press"},
    {"rightstick", "Right stick press"},
    {"start", "Start"},
    {"back", "Back"},
}};

// A key or a mouse button as its picture, a pad's control as its name.
std::string control_rml(BindingList list, const std::string &control) {
    if (const auto button = mouse_button_named(control)) {
        using enum verdite::ui::MouseButton;
        constexpr std::array pictures = {None, Left, Middle, Right, Back, Forward};
        return verdite::ui::mouse_keycap_rml(pictures.at(*button));
    }
    if (list != BindingList::buttons)
        return verdite::ui::keycap_rml(control);
    for (const auto &[name, label] : pad_control_labels)
        if (name == control)
            return verdite::rml_escaped(label);
    return verdite::rml_escaped(control);
}

void change_settings(const std::function<void(Settings &)> &change) {
    if (const auto problem = settings_change(change))
        interface_notice("The change was not saved: " + *problem);
}

std::vector<std::string> describe_slots() {
    std::vector<std::string> slots;
    slots.reserve(verdite::state_slot_count);
    for (int slot = 0; slot < verdite::state_slot_count; ++slot)
        slots.push_back(save_states_describe({verdite::StatePlace::Kind::slot, slot}).value_or("empty"));
    return slots;
}

std::vector<SavedStateChoice> describe_earlier() {
    std::vector<SavedStateChoice> earlier;
    for (const verdite::StatePlace place : save_states_history())
        if (auto holds = save_states_describe(place))
            earlier.push_back({place, std::move(*holds)});
    return earlier;
}

// The control rows' slots (binding_rows.h): each control, then one to add
// another.
class Slots final : public verdite::BindingSlots {
public:
    explicit Slots(BindingCapture &capture) : capture_(capture) {}

    int slot_count(std::string_view id) const override {
        const BindingRow *row = binding_row(id);
        return row ? static_cast<int>(std::min(bound_controls(settings(), *row).size() + 1, binding_capacity(*row)))
                   : 0;
    }
    std::string slot_rml(std::string_view id, int slot) const override {
        const BindingRow *row = binding_row(id);
        if (!row || slot < 0)
            return {};
        if (listening(id, slot))
            return "<wait>press, " + std::to_string(capture_.seconds_left(SDL_GetTicks())) + " s</wait>";
        const std::vector<std::string> held = bound_controls(settings(), *row);
        const auto at = static_cast<std::size_t>(slot);
        return at < held.size() ? control_rml(row->list, held[at]) : "<add>+</add>";
    }
    void listen(std::string_view id, int slot) override {
        using enum BindingCapture::Device;
        if (const BindingRow *row = binding_row(id); row && slot >= 0)
            capture_.listen(id, static_cast<std::size_t>(slot),
                            row->list == BindingList::buttons ? gamepad : keyboard_and_mouse, SDL_GetTicks());
    }
    void clear(std::string_view id, int slot) override {
        if (const BindingRow *row = binding_row(id); row && slot >= 0)
            change_settings([row, at = static_cast<std::size_t>(slot)](Settings &s) { unbind_control(s, *row, at); });
    }
    bool listening(std::string_view id, int slot) const override {
        return slot >= 0 && capture_.waiting_for(id, static_cast<std::size_t>(slot));
    }

private:
    BindingCapture &capture_;
};

class SettingsWindow final : public InterfaceWindow {
public:
    std::string_view name() const override { return "settings"; }
    std::string_view document() const override { return document_name; }
    InputClaim claim() const override { return InputClaim::all; }
    void input(const SDL_Event &event) override;
    bool capture(const SDL_Event &event) override;
    void action(const verdite::ui::Action &action) override;
    void frame(verdite::ui::Screen &screen) override;
    std::string showing() const override;

private:
    // The rows are made anew each time it opens: what the save states hold may
    // have changed.
    struct Menu {
        Menu(SettingsAccess access, Slots &slots)
            : table(settings_option_pages(std::move(access))), options(table, 0, &slots) {}
        verdite::OptionTable table;
        verdite::OptionMenu options;
        verdite::MenuModel model{options};
    };
    void opened() override;
    void closed() override;
    void press(verdite::MenuInput input);
    void leave_for(const std::function<void()> &request);

    BindingCapture capture_;
    Slots slots_{capture_};
    MenuInputs inputs_;
    std::unique_ptr<Menu> menu_;    // from the first opening on
    int tab_ = 0;                   // kept from one opening to the next
    std::string scrolled_to_;       // the element last scrolled into view
    bool pointing_ = false;         // the pointer moved since the last key: rows scrolled
                                    // under a still one are not chosen
    std::function<void()> request_; // asked of the save states once the menu is done with the press
};

void SettingsWindow::opened() {
    SettingsAccess access;
    access.now = settings;
    access.change = change_settings;
    access.save_state = [this] { leave_for([] { save_states_request_save(settings().save_states.slot); }); };
    access.load_state = [this](verdite::StatePlace place) { leave_for([place] { save_states_request_load(place); }); };
    access.slots = describe_slots();
    access.earlier = describe_earlier();
    access.gamepads = host_gamepads();
    if (const auto release = update_check_news()) {
        access.newer_release = release->tag;
        access.open_download_page = [page = release->page] { open_download_page(page); };
    }
    access.import_workbook = [] { interface_notice(lettering_import_workbook()); };
    access.forget_workbook = [] {
        lettering_forget_workbook();
        interface_notice("The built-in Retranslation is in use");
    };
    access.restore_fonts = [] {
        const auto problem = lettering_restore_fonts();
        interface_notice(problem ? "The fonts were not restored: " + *problem : "The port's fonts are back");
    };
    access.rebuild_fonts = [] {
        const auto problem = lettering_rebuild_fonts();
        interface_notice(problem ? "The fonts were not rebuilt: " + *problem : "The fonts are now the disc's letters");
    };
    menu_ = std::make_unique<Menu>(std::move(access), slots_);
    menu_->model.open_at(tab_);
    inputs_.reset();
    scrolled_to_.clear();
}

void SettingsWindow::closed() {
    if (menu_)
        tab_ = menu_->model.tab();
    capture_.cancel();
    if (const auto request = std::exchange(request_, nullptr))
        request();
}

// A save or a load needs the game to go on: the window closes, then asks.
void SettingsWindow::leave_for(const std::function<void()> &request) { request_ = request; }

void SettingsWindow::press(verdite::MenuInput input) {
    if (menu_->model.press(input) == verdite::MenuResult::Close || request_)
        close();
}

bool SettingsWindow::capture(const SDL_Event &event) {
    if (event.type == SDL_EVENT_MOUSE_MOTION)
        pointing_ = true;
    const bool waiting = capture_.waiting();
    if (const auto captured = capture_.take(event))
        if (const BindingRow *row = binding_row(captured->row_id)) {
            change_settings([&](Settings &s) { bind_control(s, *row, captured->slot, captured->control); });
            inputs_.reset();
        }
    return waiting && (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                       event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN);
}

void SettingsWindow::input(const SDL_Event &event) {
    if (const auto input = inputs_.take(event, SDL_GetTicks())) {
        pointing_ = false;
        press(*input);
    }
}

void SettingsWindow::action(const verdite::ui::Action &action) {
    using verdite::ui::ActionKind;
    if (capture_.waiting())
        return;
    if (action.kind == ActionKind::Hover) {
        if (pointing_)
            verdite::menu_hover(menu_->model, action.name, action.value);
    } else if (action.name == "close" || (verdite::menu_press(menu_->model, action.name, action.value) && request_)) {
        close();
    }
}

// Where the sticks rest and reach, before any deadzone: what a deadzone is set by.
std::string sticks_text() {
    const RawSticks at = host_read_sticks();
    const auto shown = [](float value) { return std::format("{:+.2f}", std::abs(value) < 0.005f ? 0.0f : value); };
    return std::format("Left stick {}, {}. Right stick {}, {}.", shown(at.left_x), shown(at.left_y),
                       shown(at.right_x), shown(at.right_y));
}

std::string prompts_rml() {
    using verdite::ui::keycap_rml;
    const auto prompt = [](const std::string &keys, const char *does) {
        return "<prompt>" + keys + " " + does + "</prompt>";
    };
    return prompt(keycap_rml("Up") + keycap_rml("Down"), "choose") +
           prompt(keycap_rml("Left") + keycap_rml("Right"), "change") + prompt(keycap_rml("Return"), "confirm") +
           prompt(keycap_rml("Delete"), "clear") + prompt(keycap_rml("Q") + keycap_rml("E"), "page") +
           prompt(keycap_rml("Escape"), "close");
}

void SettingsWindow::frame(verdite::ui::Screen &screen) {
    const std::uint64_t now_ms = SDL_GetTicks();
    capture_.give_up_when_due(now_ms);
    if (const auto input = capture_.waiting() ? std::nullopt : inputs_.repeat(now_ms))
        press(*input);
    verdite::ui::Document *page = screen.load(document_name);
    if (!page || !is_open())
        return;
    menu_->options.refresh();
    menu_->model.rows_changed();
    const verdite::MenuModel &model = menu_->model;
    const std::string title = menu_->options.tab_title(model.tab());
    page->set_text("heading", title);
    page->set_text("warning", title == "Gamepad" && !SDL_HasGamepad() ? "No gamepad is connected." : "");
    page->set_text("readout", title == "Gamepad" ? sticks_text() : "");
    page->set_rml("tabs", menu_->options.tabs_rml(model));
    page->set_rml("rows", menu_->options.rows_rml(model));
    const std::string help = menu_->options.help_rml(model);
    const bool aside = title == "Video"; // the picture shows beside it
    page->set_body_classes(aside ? "aside" : "");
    page->set_rml("help", help);
    page->set_rml("help-below", aside ? help : "");
    page->set_rml("prompts", prompts_rml());
    const std::string focused =
        model.list_open() ? "choice-" + std::to_string(model.list_choice()) : "row-" + std::to_string(model.row());
    if (std::exchange(scrolled_to_, focused) != focused)
        page->scroll_into_view(focused);
}

std::string SettingsWindow::showing() const {
    if (!menu_)
        return {};
    std::string text = menu_->options.tab_title(menu_->model.tab()) + " > " + menu_->options.focused_id(menu_->model);
    return capture_.waiting() ? text + " (listening)" : text;
}
} // namespace

std::unique_ptr<InterfaceWindow> make_settings_window() { return std::make_unique<SettingsWindow>(); }
} // namespace kf
