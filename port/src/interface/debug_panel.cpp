#include "debug_panel.h"

#include "debug_pages.h"
#include "rml.h"

#include <kf/platform/debug_tools.h>
#include <kf/platform/game_bridge.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <string>
#include <utility>

namespace kf {
namespace {
constexpr const char *document_name = "debug.rml";
constexpr const char *typed_field = "typed", *search_field = "needle";

class DebugPanel final : public InterfaceWindow {
public:
    std::string_view name() const override { return "debug"; }
    bool available() const override { return debug_tools_enabled(); }
    std::string_view document() const override { return document_name; }
    InputClaim claim() const override { return InputClaim::pointer; }
    bool capture(const SDL_Event &event) override;
    void action(const verdite::ui::Action &action) override;
    void frame(verdite::ui::Screen &screen) override;
    std::string showing() const override;

private:
    void opened() override;
    void press(const std::string &action, const std::string &value);
    void step(std::string_view id, double steps);
    void type_over(const std::string &id);
    void take_typed();
    void write(verdite::ui::Document &page);

    DebugPage page_ = DebugPage::cheats;
    DebugPanelState state_;
    std::string tip_;                        // the control last pointed at
    bool placed_ = false;                    // the Warp page's place was read once
    bool focus_typed_ = false;               // a number is to be typed over: the field has the keyboard next frame
    bool drop_focus_ = false;                // Escape was pressed in a field
    bool typing_ = false;                    // a field had the keyboard at the last frame
    verdite::ui::Document *shown_ = nullptr; // the screen's, once loaded
};

void DebugPanel::opened() {
    state_.typing.clear();
    focus_typed_ = drop_focus_ = typing_ = false;
    tip_.clear();
}

// Escape leaves a field as it was, and is the game's otherwise.
bool DebugPanel::capture(const SDL_Event &event) {
    if (!typing_ || event.type != SDL_EVENT_KEY_DOWN || event.key.scancode != SDL_SCANCODE_ESCAPE)
        return false;
    state_.typing.clear();
    drop_focus_ = true;
    return true;
}

void DebugPanel::step(std::string_view id, double steps) {
    if (const auto number = debug_number(id, state_))
        number->set(std::clamp(number->value + steps * number->step, number->least, number->most));
}

void DebugPanel::type_over(const std::string &id) {
    state_.typing = id;
    focus_typed_ = true;
}

// What was typed over a number is set, if it is a number.
void DebugPanel::take_typed() {
    const std::string id = std::exchange(state_.typing, "");
    if (id.empty() || !shown_)
        return;
    const auto number = debug_number(id, state_);
    const auto typed = debug_typed_number(shown_->field(typed_field));
    if (number && typed && *typed != number->value)
        number->set(std::clamp(*typed, number->least, number->most));
}

void DebugPanel::press(const std::string &action, const std::string &value) {
    if (action == "close")
        close();
    else if (action == "tab") {
        int page = 0;
        const auto read = std::from_chars(value.data(), value.data() + value.size(), page);
        if (read.ec == std::errc{} && page >= 0 && page < static_cast<int>(DebugPage::count))
            page_ = static_cast<DebugPage>(page);
    } else if (action == "held")
        state_.held_items_only = !state_.held_items_only;
    else if (action == "type")
        type_over(value);
    else if (action == "less" || action == "more")
        step(value, action == "less" ? -1 : 1);
    else
        debug_press(action, value, state_);
}

void DebugPanel::action(const verdite::ui::Action &action) {
    using enum verdite::ui::ActionKind;
    if (action.kind == Hover) {
        tip_ = action.value;
        return;
    }
    take_typed();
    if (action.kind == Press)
        press(action.name, action.value);
}

std::string tabs_rml(DebugPage chosen) {
    std::string out;
    for (int i = 0; i < static_cast<int>(DebugPage::count); ++i) {
        const auto page = static_cast<DebugPage>(i);
        out += "<tab" + rml::pressed("tab", std::to_string(i)) + (page == chosen ? " class=\"chosen\">" : ">") +
               debug_page_name(page) + "</tab>";
    }
    return out;
}

void DebugPanel::write(verdite::ui::Document &page) {
    page.set_body_classes(page_ == DebugPage::items ? "debug items" : "debug");
    page.set_rml("tabs", tabs_rml(page_));
    page.set_classes("held", state_.held_items_only ? "on" : "");
    page.set_rml("rows", debug_page_rml(page_, state_));
    page.set_text("tip", debug_tip(tip_));
    page.set_text("status", debug_status());
}

void DebugPanel::frame(verdite::ui::Screen &screen) {
    shown_ = screen.load(document_name);
    if (!shown_)
        return;
    if (std::exchange(drop_focus_, false))
        shown_->blur();
    if (!placed_ && kf_game_player().in_area) {
        placed_ = true;
        debug_press("do", "read", state_); // so the first nudge is from where the player is
        state_.region = kf_game_player().region;
    }
    typing_ = screen.wants_text();
    state_.item_search = shown_->field(search_field);
    // The field typed into stays as it is until it is left; the numbers around it wait.
    if (!state_.typing.empty() && !focus_typed_ && !typing_)
        take_typed();
    if (state_.typing.empty() || focus_typed_)
        write(*shown_);
    if (std::exchange(focus_typed_, false)) {
        shown_->focus_field_selected(typed_field);
        typing_ = true;
    }
}

std::string DebugPanel::showing() const {
    return debug_page_name(page_) + (state_.typing.empty() ? std::string() : " > typing " + state_.typing);
}
} // namespace

std::unique_ptr<InterfaceWindow> make_debug_panel() { return std::make_unique<DebugPanel>(); }
} // namespace kf
