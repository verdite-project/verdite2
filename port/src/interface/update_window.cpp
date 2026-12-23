#include "update_window.h"

#include "menu_input.h"

#include <kf/platform/game_bridge.h>
#include <kf/platform/update_check.h>

#include <verdite/rml_text.h>
#include <verdite/ui_keycaps.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>

namespace kf {
namespace {
constexpr const char *document_name = "update.rml";

enum class Answer : unsigned char { download, skip, later };
struct AnswerRow {
    Answer answer;
    const char *label;
};
// This build's, without its commit.
std::string running_version() {
    const char *version = SDL_GetAppMetadataProperty(SDL_PROP_APP_METADATA_VERSION_STRING);
    const std::string full = version ? version : "";
    return full.substr(0, full.find('+'));
}

constexpr std::array<AnswerRow, 3> answers = {
    {{Answer::download, "Open the download page"}, {Answer::skip, "Skip this version"}, {Answer::later, "Later"}}};

class UpdateWindow final : public InterfaceWindow {
public:
    std::string_view name() const override { return "update"; }
    std::string_view document() const override { return document_name; }
    InputClaim claim() const override { return InputClaim::all; }
    bool available() const override { return update_check_news().has_value(); }
    bool wants_to_open() override;
    void input(const SDL_Event &event) override {
        if (const auto input = inputs_.take(event, SDL_GetTicks()))
            press(*input);
    }
    void action(const verdite::ui::Action &action) override;
    void frame(verdite::ui::Screen &screen) override;
    std::string showing() const override { return release_.tag + " > " + answers[row_].label; }

private:
    void opened() override;
    void press(verdite::MenuInput input);
    void choose(Answer answer);
    std::string rows_rml() const;

    bool announced_ = false; // or too late to: play has begun
    Release release_;
    std::size_t row_ = 0;
    MenuInputs inputs_;
};

bool UpdateWindow::wants_to_open() {
    if (announced_)
        return false;
    if (kf_game_player().in_area)
        announced_ = true;
    return !announced_ && available();
}

void UpdateWindow::opened() {
    announced_ = true;
    release_ = update_check_news().value_or(Release{});
    row_ = 0;
    inputs_.reset();
}

void UpdateWindow::choose(Answer answer) {
    if (answer == Answer::download)
        open_download_page(release_.page);
    else if (answer == Answer::skip)
        update_check_skip(release_);
    close();
}

void UpdateWindow::press(verdite::MenuInput input) {
    if (input == verdite::MenuInput::Left || input == verdite::MenuInput::Up)
        row_ = (row_ + answers.size() - 1) % answers.size();
    else if (input == verdite::MenuInput::Right || input == verdite::MenuInput::Down)
        row_ = (row_ + 1) % answers.size();
    else if (input == verdite::MenuInput::Confirm)
        choose(answers[row_].answer);
    else if (input == verdite::MenuInput::Back)
        close();
}

void UpdateWindow::action(const verdite::ui::Action &action) {
    for (std::size_t row = 0; row < answers.size(); ++row) {
        if (action.value != std::to_string(row))
            continue;
        row_ = row;
        if (action.kind == verdite::ui::ActionKind::Press)
            choose(answers[row].answer);
        return;
    }
}

std::string UpdateWindow::rows_rml() const {
    std::string out;
    for (std::size_t row = 0; row < answers.size(); ++row) {
        const std::string here = std::to_string(row);
        out.append("<row data-action=\"row\" data-hover=\"row\" data-value=\"").append(here).append("\" class=\"way");
        out.append(row == row_ ? " focused" : "").append("\"><label>").append(answers[row].label);
        out.append("</label></row>");
    }
    return out;
}

void UpdateWindow::frame(verdite::ui::Screen &screen) {
    if (const auto input = inputs_.repeat(SDL_GetTicks()))
        press(*input);
    verdite::ui::Document *page = screen.load(document_name);
    if (!page || !is_open())
        return;
    using verdite::ui::keycap_rml;
    page->set_rml("words", "<p>Verdite2 " + verdite::rml_escaped(release_.tag) + " is out. You have " +
                               verdite::rml_escaped(running_version()) + ".</p>");
    page->set_rml("rows", rows_rml());
    page->set_rml("prompts", "<prompt>" + keycap_rml("Left") + keycap_rml("Right") + " choose</prompt><prompt>" +
                                 keycap_rml("Return") + " select</prompt><prompt>" + keycap_rml("Escape") +
                                 " later</prompt>");
}
} // namespace

std::unique_ptr<InterfaceWindow> make_update_window() { return std::make_unique<UpdateWindow>(); }

void open_download_page(const std::string &page) {
    if (!SDL_OpenURL(page.c_str()))
        interface_notice("No browser opened. The page is " + page);
}
} // namespace kf
