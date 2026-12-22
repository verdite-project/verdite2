#include "setup_window.h"

#include "menu_input.h"
#include "setup_list.h"
#include "setup_spec.h"

#include <kf/platform/settings.h>

#include <verdite/ui_keycaps.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <utility>

namespace kf {
namespace {
constexpr const char *document_name = "setup.rml";

struct SdlFree {
    void operator()(void *memory) const { SDL_free(memory); }
};

// The display the game's window is on.
std::optional<SetupMonitor> find_monitor() {
    int count = 0;
    const std::unique_ptr<SDL_Window *, SdlFree> windows(SDL_GetWindows(&count));
    const SDL_DisplayID display =
        windows && count > 0 ? SDL_GetDisplayForWindow(windows.get()[0]) : SDL_GetPrimaryDisplay();
    const SDL_DisplayMode *mode = display ? SDL_GetDesktopDisplayMode(display) : nullptr;
    if (!mode) {
        std::fprintf(stderr, "kf2: setup: the display is not known: %s\n", SDL_GetError());
        return std::nullopt;
    }
    const float density = mode->pixel_density > 0 ? mode->pixel_density : 1.0f;
    return SetupMonitor{static_cast<int>(static_cast<float>(mode->w) * density),
                        static_cast<int>(static_cast<float>(mode->h) * density), mode->refresh_rate};
}

class SetupWindow final : public InterfaceWindow, private verdite::SetupScreen {
public:
    std::string_view name() const override { return "setup"; }
    std::string_view document() const override { return document_name; }
    InputClaim claim() const override { return InputClaim::all; }
    bool opens_at_start() const override;
    void input(const SDL_Event &event) override;
    bool capture(const SDL_Event &event) override;
    void action(const verdite::ui::Action &action) override;
    void frame(verdite::ui::Screen &screen) override;
    std::string showing() const override;

private:
    // One run of the setup. What Finish sets is gathered, then made as one change.
    struct Run {
        explicit Run(SetupRun kind)
            : spec(setup_spec(settings(), kind, find_monitor())),
              table(setup_option_pages(
                  SettingsAccess{settings,
                                 [this](const std::function<void(Settings &)> &change) { changes.push_back(change); },
                                 {},
                                 {},
                                 {},
                                 {}})),
              setup(spec, table, ~verdite::PlatformFeatures{0}, [this](int version) {
                  changes.emplace_back([version](Settings &s) { s.interface.setup_seen = version; });
              }) {}
        Run(const Run &) = delete;
        Run &operator=(const Run &) = delete;
        verdite::SetupSpec spec;
        std::vector<std::function<void(Settings &)>> changes;
        verdite::OptionTable table;
        verdite::Setup setup;
        SetupList list{setup};
        verdite::MenuModel model{list};
    };
    void opened() override;
    void closed() override;
    // verdite::SetupScreen
    void show(const verdite::SetupPageView &view) override;
    void close() override { over_ = true; }

    void press(verdite::MenuInput input);
    void go_on();
    void go_back();
    void settle(); // after anything that may have ended it or turned the page

    std::unique_ptr<Run> run_; // from the first opening on
    MenuInputs inputs_;
    verdite::SetupStep step_ = verdite::SetupStep::Welcome;
    std::size_t page_ = 0;
    bool turned_ = false;   // another page: it starts at its first row
    bool over_ = false;     // finished, skipped or cancelled
    bool pointing_ = false; // the pointer moved since the last key: rows that move under a still one are not chosen
    std::string scrolled_to_;
};

bool SetupWindow::opens_at_start() const {
    if (const char *asked = std::getenv("KF_SETUP"))
        return std::string_view(asked) == "1";
    return settings().interface.setup_seen < setup_version;
}

void SetupWindow::opened() {
    run_ = std::make_unique<Run>(settings().interface.setup_seen < setup_version ? SetupRun::first : SetupRun::again);
    over_ = pointing_ = false;
    turned_ = true;
    inputs_.reset();
    run_->setup.start(*this);
    settle();
}

// However it was left; only Finish and Skip leave changes behind.
void SetupWindow::closed() {
    const std::vector<std::function<void(Settings &)>> changes = std::exchange(run_->changes, {});
    if (changes.empty())
        return;
    const auto problem = settings_change([&changes](Settings &s) {
        for (const auto &change : changes)
            change(s);
    });
    if (problem)
        interface_notice("The setup was not saved: " + *problem);
}

void SetupWindow::show(const verdite::SetupPageView &view) {
    turned_ = turned_ || view.step != step_ || view.page != page_;
    step_ = view.step;
    page_ = view.page;
    run_->list.show(view);
}

void SetupWindow::settle() {
    if (over_) {
        InterfaceWindow::close();
        return;
    }
    if (std::exchange(turned_, false)) {
        run_->model.open_at(0);
        scrolled_to_.clear();
    }
}

void SetupWindow::go_on() {
    if (step_ == verdite::SetupStep::Page)
        run_->setup.next();
    else if (step_ == verdite::SetupStep::Summary)
        run_->setup.finish();
}

// From the welcome only a run from the settings is left this way: the first
// one is finished or skipped.
void SetupWindow::go_back() {
    if (step_ != verdite::SetupStep::Welcome)
        run_->setup.back();
    else if (settings().interface.setup_seen >= setup_version)
        over_ = true;
}

void SetupWindow::press(verdite::MenuInput input) {
    if (input == verdite::MenuInput::NextTab)
        go_on();
    else if (input == verdite::MenuInput::PreviousTab || run_->model.press(input) == verdite::MenuResult::Close)
        go_back();
    settle();
}

bool SetupWindow::capture(const SDL_Event &event) {
    if (event.type == SDL_EVENT_MOUSE_MOTION)
        pointing_ = true;
    return false;
}

void SetupWindow::input(const SDL_Event &event) {
    if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.gbutton.button == SDL_GAMEPAD_BUTTON_START) {
        press(verdite::MenuInput::NextTab);
        return;
    }
    if (const auto input = inputs_.take(event, SDL_GetTicks())) {
        pointing_ = false;
        press(*input);
    }
}

void SetupWindow::action(const verdite::ui::Action &action) {
    if (action.kind == verdite::ui::ActionKind::Press)
        verdite::menu_press(run_->model, action.name, action.value);
    else if (action.kind == verdite::ui::ActionKind::Hover && pointing_)
        verdite::menu_hover(run_->model, action.name, action.value);
    settle();
}

std::string prompts_rml() {
    using verdite::ui::keycap_rml;
    const auto prompt = [](const std::string &keys, const char *does) {
        return "<prompt>" + keys + " " + does + "</prompt>";
    };
    return prompt(keycap_rml("Up") + keycap_rml("Down"), "choose") +
           prompt(keycap_rml("Left") + keycap_rml("Right"), "change") + prompt(keycap_rml("Return"), "select") +
           prompt(keycap_rml("E"), "next page") + prompt(keycap_rml("Escape"), "back");
}

void SetupWindow::frame(verdite::ui::Screen &screen) {
    if (const auto input = inputs_.repeat(SDL_GetTicks()))
        press(*input);
    verdite::ui::Document *page = screen.load(document_name);
    if (!page || !is_open())
        return;
    run_->model.rows_changed();
    const verdite::MenuModel &model = run_->model;
    page->set_rml("steps", run_->list.steps_rml());
    page->set_rml("heading", run_->list.heading_rml());
    page->set_rml("rows", run_->list.rows_rml(model));
    // Only a page's rows have help: the welcome and the summary take its column too.
    page->set_body_classes(step_ == verdite::SetupStep::Page ? "setup" : "setup wide");
    page->set_rml("help", run_->list.help_rml(model.row()));
    page->set_rml("prompts", prompts_rml());
    const std::string focused =
        model.list_open() ? "choice-" + std::to_string(model.list_choice()) : "row-" + std::to_string(model.row());
    if (std::exchange(scrolled_to_, focused) != focused)
        page->scroll_into_view(focused);
}

std::string SetupWindow::showing() const { return run_ ? run_->list.showing(run_->model.row()) : ""; }
} // namespace

std::unique_ptr<InterfaceWindow> make_setup_window() { return std::make_unique<SetupWindow>(); }
} // namespace kf
