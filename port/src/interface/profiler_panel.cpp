#include "profiler_panel.h"

#include "profiler_view.h"
#include "rml.h"

#include <kf/platform/profiler.h>
#include <kf/platform/settings.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <optional>
#include <utility>

namespace kf {
namespace {
constexpr const char *document_name = "profiler.rml";
constexpr const char *graph_id = "graph", *gpu_graph_id = "gpugraph";
constexpr double ns_per_second = 1e9;
constexpr Uint64 written_every_ms = 250; // the texts: read, not watched

std::optional<std::uint64_t> whole_number(const std::string &text) {
    std::uint64_t number = 0;
    const auto read = std::from_chars(text.data(), text.data() + text.size(), number);
    return read.ec == std::errc{} && read.ptr == text.data() + text.size() ? std::optional(number) : std::nullopt;
}

std::string shown_number(const char *format, double value) {
    std::array<char, 32> text{};
    std::snprintf(text.data(), text.size(), format, value);
    return text.data();
}

class ProfilerPanel final : public InterfaceWindow {
public:
    std::string_view name() const override { return "profiler"; }
    std::string_view document() const override { return document_name; }
    InputClaim claim() const override { return InputClaim::pointer; }
    bool opens_at_start() const override { return profiler_opens_at_start(); }
    bool capture(const SDL_Event &event) override;
    void action(const verdite::ui::Action &action) override;
    void frame(verdite::ui::Screen &screen) override;
    std::string showing() const override;

private:
    void opened() override;
    void closed() override;
    void press(const std::string &action, const std::string &value);
    void step_window(double by);
    void step_spike(double by);
    void save();
    void point(const std::vector<const verdite::ProfiledFrame *> &frames);
    void write(verdite::ui::Document &page, const std::vector<const verdite::ProfiledFrame *> &frames);
    std::string controls_rml() const;
    ProfileGraph graph(const verdite::ProfileSummary &summary) const;

    double window_s_ = 3;
    bool with_waits_ = false, fits_tallest_ = false;
    ProfileSort sort_ = ProfileSort::self;
    std::optional<std::uint64_t> pointed_, picked_; // frames, by number
    verdite::ui::Point pointer_{-1, -1};            // in the frame's pixels
    std::optional<verdite::ui::Area> graph_area_, gpu_area_;
    std::string status_;
    Uint64 written_ms_ = 0; // 0: at the next frame
};

void ProfilerPanel::opened() {
    ProfilerSwitches switches = profiler_switches();
    if (!profiler_recording())
        profiler_clear(); // of another time
    switches.panel_open = true;
    switches.paused = false;
    profiler_set_switches(switches);
    pointed_.reset();
    picked_.reset();
    status_.clear();
    written_ms_ = 0;
}

void ProfilerPanel::closed() {
    ProfilerSwitches switches = profiler_switches();
    switches.panel_open = switches.paused = false;
    profiler_set_switches(switches);
}

// The graphs are not the document's: the pointer over them is followed here.
bool ProfilerPanel::capture(const SDL_Event &event) {
    if (event.type == SDL_EVENT_MOUSE_MOTION) {
        const float density = SDL_GetWindowPixelDensity(SDL_GetWindowFromID(event.motion.windowID));
        pointer_ = {event.motion.x * std::max(density, 0.1f), event.motion.y * std::max(density, 0.1f)};
        return false;
    }
    if (event.type != SDL_EVENT_MOUSE_BUTTON_DOWN || event.button.button != SDL_BUTTON_LEFT || !pointed_)
        return false;
    picked_ = picked_ == pointed_ ? std::nullopt : pointed_;
    written_ms_ = 0;
    return true;
}

void ProfilerPanel::step_window(double by) { window_s_ = std::clamp(window_s_ + by, 0.5, 12.0); }

void ProfilerPanel::step_spike(double by) { profiler_set_spike_ms(static_cast<float>(profiler_spike_ms() + by)); }

void ProfilerPanel::save() {
    const ProfileSaved saved = profiler_save_named_by_time();
    status_ = saved.problem.empty() ? "Saved " + saved.path : saved.problem;
}

void ProfilerPanel::press(const std::string &action, const std::string &value) {
    ProfilerSwitches switches = profiler_switches();
    if (action == "close")
        close();
    else if (action == "pause") {
        switches.paused = !switches.paused;
        profiler_set_switches(switches);
    } else if (action == "keep_on") {
        switches.keep_on = !switches.keep_on;
        profiler_set_switches(switches);
    } else if (action == "clear")
        profiler_clear();
    else if (action == "save")
        save();
    else if (action == "waits")
        with_waits_ = !with_waits_;
    else if (action == "fit")
        fits_tallest_ = !fits_tallest_;
    else if (action == "window")
        step_window(value == "less" ? -0.5 : 0.5);
    else if (action == "spike")
        step_spike(value == "less" ? -1 : 1);
    else if (action == "all")
        picked_.reset();
    else if (action == "pick")
        picked_ = whole_number(value);
    else if (const auto column = whole_number(value);
             action == "sort" && column && *column < static_cast<std::uint64_t>(ProfileSort::count))
        sort_ = static_cast<ProfileSort>(*column);
}

void ProfilerPanel::action(const verdite::ui::Action &action) {
    if (action.kind != verdite::ui::ActionKind::Press)
        return;
    press(action.name, action.value);
    written_ms_ = 0;
}

std::string check_rml(const char *action, const char *label, bool on) {
    return "<check" + rml::pressed(action, "") + (on ? " class=\"on\">" : ">") + "<box/>" + label + "</check>";
}

std::string stepped_rml(const char *action, const std::string &label) {
    return "<step>" + rml::button(action, "less", "-") + rml::text("span", label) + rml::button(action, "more", "+") + "</step>";
}

std::string ProfilerPanel::controls_rml() const {
    const ProfilerSwitches switches = profiler_switches();
    const float spike = profiler_spike_ms();
    return "<line>" + rml::button("pause", "", switches.paused ? "Go on" : "Pause") + rml::button("clear", "", "Clear") +
           rml::button("save", "", "Save CSV") + check_rml("keep_on", "Record while closed", switches.keep_on) + "</line><line>" +
           stepped_rml("window", "Last " + shown_number("%.1f s", window_s_)) +
           stepped_rml("spike", spike > 0 ? "Spike past " + shown_number("%.0f ms", spike) : "Spike: automatic") +
           check_rml("waits", "Show idle", with_waits_) + check_rml("fit", "Fit tallest", fits_tallest_) + "</line>";
}

ProfileGraph ProfilerPanel::graph(const verdite::ProfileSummary &summary) const {
    const int rate = settings().display.frame_rate;
    ProfileGraph graph;
    graph.threshold_ms = verdite::spike_threshold_ms(summary, profiler_spike_ms());
    graph.target_ms = rate > 0 ? 1000.0 / rate : 0;
    graph.with_waits = with_waits_;
    graph.fits_tallest = fits_tallest_;
    graph.marked = pointed_ ? pointed_ : picked_;
    return graph;
}

void ProfilerPanel::point(const std::vector<const verdite::ProfiledFrame *> &frames) {
    pointed_.reset();
    for (const auto &area : {graph_area_, gpu_area_}) {
        if (!area || pointer_.y < area->y || pointer_.y >= area->y + area->height)
            continue;
        if (const verdite::ProfiledFrame *frame = profile_frame_at(*area, frames, pointer_.x))
            pointed_ = frame->number;
    }
    if (picked_ && !profiler_frames().frame(*picked_))
        picked_.reset(); // it is no longer kept
}

void ProfilerPanel::write(verdite::ui::Document &page, const std::vector<const verdite::ProfiledFrame *> &frames) {
    const verdite::FrameProfile &profile = profiler_frames();
    const verdite::ProfileSummary summary = verdite::profile_summary(frames);
    const verdite::ProfiledFrame *picked = picked_ ? profile.frame(*picked_) : nullptr;
    const ProfiledFrames told = picked ? ProfiledFrames(&picked, 1) : ProfiledFrames(frames);
    page.set_rml("controls", controls_rml());
    page.set_rml("summary", profile_summary_rml(summary));
    page.set_rml("legend", profile_legend_rml());
    page.set_rml("tables", (picked ? "<line><name>One picture only</name>" + rml::button("all", "", "All of them") + "</line>" : "") +
                               profile_table_rml(profile, told, sort_) + profile_gpu_rml(profile, told));
    page.set_rml("spikes", profile_spikes_rml(frames, verdite::spike_threshold_ms(summary, profiler_spike_ms())));
    page.set_text("status", status_.empty() ? "Shift+P closes this. Point at a column for its picture; press it to see it alone."
                                            : status_);
}

void ProfilerPanel::frame(verdite::ui::Screen &screen) {
    verdite::ui::Document *page = screen.load(document_name);
    if (!page)
        return;
    const verdite::FrameProfile &profile = profiler_frames();
    const auto frames = verdite::frames_within(profile, static_cast<std::uint64_t>(window_s_ * ns_per_second));
    graph_area_ = page->area(graph_id);
    gpu_area_ = page->area(gpu_graph_id);
    point(frames);
    if (const Uint64 now = SDL_GetTicks(); written_ms_ == 0 || now - written_ms_ >= written_every_ms) {
        write(*page, frames);
        written_ms_ = std::max<Uint64>(now, 1);
    }
    const auto told = pointed_ ? pointed_ : picked_;
    const verdite::ProfiledFrame *one = told ? profile.frame(*told) : nullptr;
    page->set_text("pointed", one ? profile_frame_text(profile, *one) : "");
    if (!graph_area_ || graph_area_->width <= 0) // not laid out yet
        return;
    const ProfileGraph drawn = graph(verdite::profile_summary(frames));
    verdite::ui::Canvas &canvas = screen.canvas(verdite::ui::Layer::Front);
    draw_profile_graph(canvas, *graph_area_, profile, frames, drawn);
    if (gpu_area_)
        draw_gpu_graph(canvas, *gpu_area_, frames, drawn);
}

std::string ProfilerPanel::showing() const {
    return std::to_string(profiler_frames().frames().size()) + " frames" + (profiler_switches().paused ? ", paused" : "") +
           (picked_ ? ", picked " + std::to_string(*picked_) : "");
}
} // namespace

std::unique_ptr<InterfaceWindow> make_profiler_panel() { return std::make_unique<ProfilerPanel>(); }
} // namespace kf
