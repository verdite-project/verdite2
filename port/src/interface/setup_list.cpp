#include "setup_list.h"

#include <verdite/option_menu.h>
#include <verdite/rml_text.h>

#include <algorithm>
#include <cstdio>
#include <optional>

namespace kf {
namespace {
using verdite::MenuRowKind;
using verdite::MenuRowShape;
using verdite::OptionKind;
using verdite::rml_escaped;
using verdite::SetupStep;
constexpr const char *keep_label = "Keep as is";
constexpr const char *keep_help = "Custom: set by hand. Choose a style to replace it, or keep it as it is.";
constexpr const char *gpu_cost_note = "Higher GPU cost.";
constexpr const char *tier_label = "Set everything to";
constexpr double continuous_steps = 20; // a Number with step 0 moves a twentieth a press

// Paragraphs apart by a blank line.
std::string paragraphs_rml(std::string_view text) {
    constexpr std::string_view gap = "\n\n";
    std::string out;
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t end = std::min(text.find(gap, at), text.size());
        out += "<p>" + rml_escaped(text.substr(at, end - at)) + "</p>";
        at = end + gap.size();
    }
    return out;
}

std::string bar_rml(double share) {
    std::array<char, 16> percent{};
    std::snprintf(percent.data(), percent.size(), "%.1f%%", share * 100.0);
    return "<bar><fill style=\"width: " + std::string(percent.data()) + "\"/></bar>";
}

std::string arrow_rml(int row, int delta) {
    return "<arrow data-action=\"step\" data-value=\"" + std::to_string(row) + ":" + std::to_string(delta) + "\">" +
           (delta < 0 ? "&lt;" : "&gt;") + "</arrow>";
}

std::string help_block(const std::string &title, const std::string &text) {
    return "<h2>" + rml_escaped(title) + "</h2>" + (text.empty() ? "" : "<p>" + rml_escaped(text) + "</p>");
}
} // namespace

void SetupList::show(const verdite::SetupPageView &view) {
    view_ = view;
    lines_.clear();
    switch (view_.step) {
    case SetupStep::Welcome:
        for (std::size_t i = 0; i < view_.presets.size(); ++i)
            lines_.push_back({LineKind::preset, view_.presets[i]->label, "", i});
        lines_.push_back({LineKind::way, view_.welcome->skip_label, "skip"});
        return;
    case SetupStep::Page:
        if (!view_.tiers.empty())
            lines_.push_back({LineKind::tier, tier_label});
        for (std::size_t i = 0; i < view_.items.size(); ++i) {
            const auto *group = std::get_if<verdite::SetupGroupView>(&view_.items[i]);
            const auto *option = std::get_if<verdite::SetupOptionView>(&view_.items[i]);
            if (group)
                lines_.push_back({LineKind::group, group->group->label, "", i});
            else if (option)
                lines_.push_back({LineKind::option, option->row.row->label, "", i});
        }
        lines_.push_back({LineKind::way, "Next", "next"});
        lines_.push_back({LineKind::way, "Back", "back"});
        return;
    case SetupStep::Summary:
        for (const verdite::SetupSummarySection &section : view_.summary) {
            lines_.push_back({LineKind::heading, std::string(section.title)});
            for (const verdite::SetupSummaryLine &line : section.lines)
                lines_.push_back({LineKind::answer, std::string(line.label), line.value});
        }
        lines_.push_back({LineKind::way, "Finish", "finish"});
        lines_.push_back({LineKind::way, "Back", "back"});
        return;
    }
}

const SetupList::Line *SetupList::line_at(int row) const {
    const auto at = static_cast<std::size_t>(row);
    return row >= 0 && at < lines_.size() ? &lines_[at] : nullptr;
}
const verdite::SetupGroupView &SetupList::group(const Line &line) const {
    return std::get<verdite::SetupGroupView>(view_.items.at(line.index));
}
const verdite::SetupOptionView &SetupList::option(const Line &line) const {
    return std::get<verdite::SetupOptionView>(view_.items.at(line.index));
}

namespace {
// "Keep as is", where it is offered, stands before the choices.
int kept_places(const verdite::SetupGroupView &group) { return group.keep_offered ? 1 : 0; }

MenuRowShape group_shape(const verdite::SetupGroupView &group) {
    const int before = kept_places(group);
    const int current = group.chosen ? static_cast<int>(*group.chosen) + before : before - 1;
    return {MenuRowKind::Choice, true, static_cast<int>(group.group->choices.size()) + before, current};
}

MenuRowShape option_shape(const verdite::OptionRowView &view) {
    switch (view.row->kind) {
    case OptionKind::Toggle:
        return {MenuRowKind::Toggle, true, 2, std::get<bool>(view.value) ? 1 : 0};
    case OptionKind::Choice:
        return {MenuRowKind::Choice, true, static_cast<int>(view.row->choices.size()),
                verdite::option_choice_index(*view.row, view.value)};
    case OptionKind::Number:
        return {MenuRowKind::Number};
    case OptionKind::Action:
    case OptionKind::Status:
        break;
    }
    return {MenuRowKind::Status};
}
} // namespace

MenuRowShape SetupList::shape(int, int row) const {
    const Line *line = line_at(row);
    if (!line)
        return {};
    switch (line->kind) {
    case LineKind::heading:
        return {MenuRowKind::Heading};
    case LineKind::answer:
        return {MenuRowKind::Status};
    case LineKind::preset:
    case LineKind::way:
        return {MenuRowKind::Action};
    case LineKind::tier:
        return {MenuRowKind::Choice, true, static_cast<int>(view_.tiers.size()),
                view_.page_tier ? static_cast<int>(*view_.page_tier) : -1};
    case LineKind::group:
        return group_shape(group(*line));
    case LineKind::option:
        return option_shape(option(*line).row);
    }
    return {};
}

// Each of these makes the setup show its new state, which makes the lines anew:
// nothing of a line is used after it.
void SetupList::choose(int, int row, int choice) {
    const Line *line = line_at(row);
    if (!line || choice < 0)
        return;
    const auto at = static_cast<std::size_t>(choice);
    if (line->kind == LineKind::tier && at < view_.tiers.size()) {
        setup_.choose_page_tier(view_.tiers[at]->id);
    } else if (line->kind == LineKind::group) {
        const verdite::SetupGroupView &chosen = group(*line);
        const auto before = static_cast<std::size_t>(kept_places(chosen));
        if (at < before)
            setup_.keep(chosen.group->id);
        else
            setup_.choose(chosen.group->id, at - before);
    } else if (line->kind == LineKind::option) {
        const verdite::OptionRow &chosen = *option(*line).row.row;
        if (chosen.kind == OptionKind::Toggle)
            setup_.set_option(chosen.id, choice == 1);
        else if (at < chosen.choices.size())
            setup_.set_option(chosen.id, chosen.choices[at].value);
    }
}

void SetupList::step(int, int row, int delta) {
    const Line *line = line_at(row);
    if (!line || line->kind != LineKind::option)
        return;
    const verdite::OptionRowView &view = option(*line).row;
    const verdite::OptionRow &spec = *view.row;
    if (spec.kind != OptionKind::Number)
        return;
    const double by = spec.step > 0 ? spec.step : (spec.max - spec.min) / continuous_steps;
    setup_.set_option(spec.id, std::clamp(std::get<double>(view.value) + by * delta, spec.min, spec.max));
}

void SetupList::activate(int, int row) {
    const Line *line = line_at(row);
    if (!line)
        return;
    if (line->kind == LineKind::preset)
        setup_.choose_preset(view_.presets[line->index]->id);
    else if (line->kind == LineKind::way)
        setup_.command(line->value);
}

// ---- As RML ----

std::string SetupList::steps_rml() const {
    if (view_.step == SetupStep::Welcome)
        return "<p>Welcome</p>";
    return "<p>Step " + std::to_string(view_.page + 1) + " of " + std::to_string(view_.page_count + 1) + "</p>";
}

std::string SetupList::heading_rml() const {
    if (view_.step == SetupStep::Summary)
        return "<h1>Ready</h1><p class=\"dim\">These choices will be applied:</p>";
    if (view_.welcome)
        return "<h1>" + rml_escaped(view_.welcome->title) + "</h1>" + paragraphs_rml(view_.welcome->text) +
               "<p class=\"prompt\">" + rml_escaped(view_.welcome->prompt) + "</p>";
    if (!view_.spec_page)
        return {};
    // Several paragraphs explain and are meant to be read; one is an aside.
    const std::string &text = view_.spec_page->text;
    const bool explains = text.find("\n\n") != std::string::npos;
    return "<h1>" + rml_escaped(view_.spec_page->title) + "</h1><div class=\"" + (explains ? "read" : "dim") + "\">" +
           paragraphs_rml(text) + "</div>";
}

std::vector<std::string> SetupList::answers(const Line &line) const {
    std::vector<std::string> names;
    if (line.kind == LineKind::tier) {
        for (const verdite::SetupTier *tier : view_.tiers)
            names.push_back(tier->label);
    } else if (line.kind == LineKind::group) {
        const verdite::SetupGroupView &shown = group(line);
        if (shown.keep_offered)
            names.emplace_back(keep_label);
        for (const verdite::SetupChoice &choice : shown.group->choices)
            names.push_back(choice.label);
    } else if (line.kind == LineKind::option) {
        for (const verdite::OptionChoice &choice : option(line).row.row->choices)
            names.push_back(choice.label);
    }
    return names;
}

std::string SetupList::answer_now(const Line &line, const MenuRowShape &shape) const {
    if (line.kind == LineKind::answer)
        return line.value;
    if (line.kind == LineKind::option && shape.kind != MenuRowKind::Choice)
        return verdite::option_value_label(*option(line).row.row, option(line).row.value);
    if (shape.kind != MenuRowKind::Choice)
        return {};
    const std::vector<std::string> names = answers(line);
    const auto at = static_cast<std::size_t>(shape.current);
    return shape.current >= 0 && at < names.size() ? names[at] : "Custom";
}

std::string SetupList::list_rml(const Line &line, const verdite::MenuModel &model) const {
    const std::vector<std::string> names = answers(line);
    const int current = shape(0, model.row()).current;
    std::string out = "<list>";
    for (int choice = 0; choice < static_cast<int>(names.size()); ++choice) {
        const std::string here = std::to_string(choice);
        const std::string classes =
            std::string(choice == model.list_choice() ? "highlighted " : "") + (choice == current ? "chosen" : "");
        out += "<choice id=\"choice-";
        out.append(here).append("\" data-action=\"choice\" data-value=\"").append(here);
        out.append("\" class=\"").append(classes).append("\">");
        out += rml_escaped(names[static_cast<std::size_t>(choice)]) + "</choice>";
    }
    return out + "</list>";
}

std::string SetupList::row_rml(int row, const verdite::MenuModel &model) const {
    const Line &line = lines_[static_cast<std::size_t>(row)];
    if (line.kind == LineKind::heading)
        return "<row class=\"heading\">" + rml_escaped(line.label) + "</row>";
    const MenuRowShape now = shape(0, row);
    const bool focused = model.row() == row;
    const bool open = focused && model.list_open();
    const char *kind = line.kind == LineKind::preset   ? "card"
                       : line.kind == LineKind::way    ? "way"
                       : line.kind == LineKind::answer ? "status"
                                                       : "choice";
    const std::string here = std::to_string(row);
    std::string out = "<row id=\"row-" + here + "\" data-action=\"row\" data-hover=\"row\" data-value=\"" + here +
                      "\" class=\"" + kind + (focused ? " focused" : "") + (open ? " open" : "") + "\"><label>" +
                      rml_escaped(line.label) + "</label>";
    if (line.kind == LineKind::preset) {
        const verdite::SetupPreset &preset = *view_.presets[line.index];
        return out + "<note>" + rml_escaped(preset.help) + "</note><note class=\"dim\">" + rml_escaped(preset.summary) +
               "</note></row>";
    }
    const bool steps = focused && (now.kind == MenuRowKind::Choice || now.kind == MenuRowKind::Number);
    if (line.kind != LineKind::way)
        out += (steps ? arrow_rml(row, -1) : "") + "<value>" + rml_escaped(answer_now(line, now)) + "</value>";
    if (now.kind == MenuRowKind::Number)
        out += bar_rml(verdite::option_number_share(*option(line).row.row, option(line).row.value));
    else if (line.kind == LineKind::option && option(line).look == verdite::SetupOptionLook::Slider &&
             now.choice_count > 1 && now.current >= 0)
        out += bar_rml(static_cast<double>(now.current) / (now.choice_count - 1));
    out += std::string(steps ? arrow_rml(row, 1) : "") + "</row>";
    return open ? out + list_rml(line, model) : out;
}

std::string SetupList::rows_rml(const verdite::MenuModel &model) const {
    std::string out;
    for (int row = 0; row < row_count(0); ++row)
        out += row_rml(row, model);
    return out;
}

std::string SetupList::help_rml(int row) const {
    const Line *line = line_at(row);
    if (!line)
        return {};
    const auto note = [](std::string_view text) { return "<p class=\"note\">" + rml_escaped(text) + "</p>"; };
    if (line->kind == LineKind::tier) {
        std::string out = help_block(tier_label, "");
        for (const verdite::SetupTier *tier : view_.tiers)
            out += "<p><b>" + rml_escaped(tier->label) + "</b>: <span>" + rml_escaped(tier->help) + "</span></p>";
        return out;
    }
    if (line->kind == LineKind::option)
        return help_block(line->label, option(*line).row.row->help);
    if (line->kind != LineKind::group)
        return {};
    const verdite::SetupGroupView &shown = group(*line);
    if (!shown.chosen)
        return help_block(line->label, shown.group->help) + note(keep_help);
    const verdite::SetupChoice &choice = shown.group->choices[*shown.chosen];
    return help_block(line->label, choice.help) + (choice.higher_gpu_cost ? note(gpu_cost_note) : "");
}

std::string SetupList::showing(int row) const {
    std::string page = view_.step == SetupStep::Welcome   ? "Welcome"
                       : view_.step == SetupStep::Summary ? "Summary"
                                                          : view_.spec_page->title;
    const Line *line = line_at(row);
    if (!line)
        return page;
    const std::string answer = answer_now(*line, shape(0, row));
    return page + " > " + line->label + (answer.empty() ? "" : " = " + answer);
}
} // namespace kf
