#include "profiler_view.h"

#include "rml.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <numeric>

namespace kf {
namespace {
using verdite::ProfiledFrame;
using verdite::ProfileSummary;
using verdite::SectionKind;
using verdite::SectionSummary;
using verdite::ui::Area;
using verdite::ui::Canvas;
using verdite::ui::Colour;
using verdite::ui::Fill;

constexpr double ns_per_ms = 1e6;
constexpr double sixtieth_ms = 1000.0 / 60;
constexpr float least_column_px = 2;
constexpr std::size_t most_spikes = 24;

// The graphs' own ground whatever the theme: the kinds' colours are chosen for a dark one.
constexpr Colour ground{0.04f, 0.045f, 0.075f, 1}, grid{0.28f, 0.28f, 0.33f, 1}, ink{0.61f, 0.61f, 0.65f, 1};
constexpr Colour spike_mark{0.863f, 0.235f, 0.239f, 1}, picked_mark{0.94f, 0.94f, 0.94f, 0.9f};
constexpr Colour gpu_colour{0.596f, 0.529f, 0.937f, 1};

struct KindLook {
    SectionKind kind;
    const char *label;
    const char *rgb;
    Colour colour;
};
// Stacked in this order from the bottom.
constexpr std::array<KindLook, 5> kinds = {{
    {SectionKind::game, "Game", "#338ced", {0.200f, 0.549f, 0.929f, 1}},
    {SectionKind::hook, "Port hooks", "#e76624", {0.906f, 0.400f, 0.141f, 1}},
    {SectionKind::runtime, "Port", "#00a888", {0.000f, 0.659f, 0.533f, 1}},
    {SectionKind::swap, "Waiting for GPU", "#d28e05", {0.824f, 0.557f, 0.020f, 1}},
    {SectionKind::wait, "Idle", "#5c5c66", {0.361f, 0.361f, 0.400f, 1}},
}};

double ms(std::uint64_t ns) { return static_cast<double>(ns) / ns_per_ms; }

std::string shown(const char *format, double value) {
    std::array<char, 48> text{};
    std::snprintf(text.data(), text.size(), format, value);
    return text.data();
}

std::string swatch(SectionKind kind) {
    const auto look = std::ranges::find(kinds, kind, &KindLook::kind);
    return "<swatch style=\"background-color: " + std::string(look->rgb) + ";\"/>";
}

std::string cell(std::string_view text) { return rml::text("num", text); }

struct SortColumn {
    ProfileSort sort;
    const char *label;
    double (*key)(const SectionSummary &);
};
constexpr std::array<SortColumn, 4> columns = {{
    {ProfileSort::self, "self ms", [](const SectionSummary &s) { return s.self_ms; }},
    {ProfileSort::most, "most", [](const SectionSummary &s) { return s.self_most_ms; }},
    {ProfileSort::inclusive, "with inner", [](const SectionSummary &s) { return s.inclusive_ms; }},
    {ProfileSort::calls, "calls", [](const SectionSummary &s) { return s.calls; }},
}};

std::string heading(const char *tag, ProfileSort sort, const char *label, ProfileSort chosen) {
    const std::string name(tag);
    return "<" + name + (sort == chosen ? " class=\"chosen\"" : "") +
           rml::pressed("sort", std::to_string(static_cast<int>(sort))) + ">" + label + "</" + name + ">";
}

// The frames as columns, oldest at the left.
struct Columns {
    std::size_t count = 0;
    float width_px = 0;
    std::size_t first_of(std::size_t column, std::size_t frames) const { return column * frames / count; }
};
Columns columns_of(const Area &area, std::size_t frames) {
    const auto most = static_cast<std::size_t>(std::max(area.width / least_column_px, 1.0f));
    const std::size_t count = std::min(frames, most);
    return {count, count ? area.width / static_cast<float>(count) : 0};
}

template <typename Height>
const ProfiledFrame *tallest(ProfiledFrames frames, const Columns &columns, std::size_t column, Height height) {
    const std::size_t first = columns.first_of(column, frames.size());
    const std::size_t end = std::max(columns.first_of(column + 1, frames.size()), first + 1);
    return *std::ranges::max_element(frames.subspan(first, end - first), {}, height);
}

std::uint64_t shown_ns(const ProfiledFrame &frame, const ProfileGraph &graph) {
    return frame.total_ns - (graph.with_waits ? 0 : frame.wait_ns);
}

double scale_ms(ProfiledFrames frames, const ProfileGraph &graph) {
    double most = 2 * std::max(graph.target_ms, sixtieth_ms);
    if (graph.fits_tallest && !frames.empty()) {
        most = 0.1;
        for (const ProfiledFrame *frame : frames)
            most = std::max(most, ms(shown_ns(*frame, graph)) * 1.05);
    }
    return most;
}

void draw_level(Canvas &canvas, const Area &area, double level_ms, double most_ms) {
    if (level_ms <= 0 || level_ms >= most_ms)
        return;
    const float size_px = std::max(area.height * 0.09f, 9.0f);
    const float y = area.y + area.height * static_cast<float>(1 - level_ms / most_ms);
    canvas.line({area.x, y}, {area.x + area.width, y}, grid);
    canvas.text({area.x + 4, y - size_px * 1.3f}, shown("%.1f ms", level_ms), ink, size_px);
}

void draw_stack(Canvas &canvas, const Area &column, const verdite::FrameProfile &profile, const ProfiledFrame &frame,
                double most_ms, bool with_waits) {
    std::array<std::uint64_t, kinds.size()> by_kind{};
    for (std::size_t i = 0; i < frame.sections.size(); ++i)
        by_kind[static_cast<std::size_t>(profile.sections()[i].kind)] += frame.sections[i].self_ns;
    float bottom = column.y + column.height;
    for (const KindLook &look : kinds) {
        const std::uint64_t ns = by_kind[static_cast<std::size_t>(look.kind)];
        if (ns == 0 || (look.kind == SectionKind::wait && !with_waits))
            continue;
        const float height = std::min(static_cast<float>(ms(ns) / most_ms) * column.height, bottom - column.y);
        bottom -= height;
        canvas.rect({column.x, bottom, column.width, height}, look.colour, Fill::Solid);
    }
}
} // namespace

std::string profile_summary_rml(const ProfileSummary &summary) {
    if (summary.frames == 0)
        return rml::text("p", "No frames yet.");
    std::string gpu = summary.gpu_pass_average_ms.empty() ? "" : ", GPU " + shown("%.2f ms", summary.gpu_average_ms);
    return rml::text("p", shown("%.1f pictures a second", summary.per_second) + ": work " +
                              shown("%.2f ms", summary.work_average_ms) + ", waiting for GPU " +
                              shown("%.2f", summary.swap_average_ms) + ", idle " + shown("%.2f", summary.wait_average_ms) + gpu) +
           rml::text("p", "Work: median " + shown("%.2f", summary.work_median_ms) + ", 99% under " +
                              shown("%.2f", summary.work_p99_ms) + ", most " + shown("%.2f ms", summary.work_most_ms) +
                              ".  Picture to picture: median " + shown("%.2f", summary.frame_median_ms) + ", most " +
                              shown("%.2f ms", summary.frame_most_ms));
}

std::string profile_legend_rml() {
    std::string out;
    for (const KindLook &look : kinds)
        out += "<kind>" + swatch(look.kind) + look.label + "</kind>";
    return out;
}

std::string profile_table_rml(const verdite::FrameProfile &profile, ProfiledFrames frames, ProfileSort sort) {
    std::vector<SectionSummary> rows = verdite::section_summaries(profile, frames);
    const auto name_of = [&](const SectionSummary &row) { return profile.sections()[row.section].name; };
    if (sort == ProfileSort::name)
        std::ranges::stable_sort(rows, {}, name_of);
    else if (const auto column = std::ranges::find(columns, sort, &SortColumn::sort); column != columns.end())
        std::ranges::stable_sort(rows, std::ranges::greater{}, column->key);
    // (not "head": RmlUi reads that as the document's own)
    std::string out = "<columns>" + heading("name", ProfileSort::name, "Section", sort);
    for (const SortColumn &column : columns)
        out += heading("num", column.sort, column.label, sort);
    out += "<num>of work</num></columns>";
    for (const SectionSummary &row : rows)
        out += "<section>" + swatch(profile.sections()[row.section].kind) + rml::text("name", name_of(row)) +
               cell(shown("%.3f", row.self_ms)) + cell(shown("%.3f", row.self_most_ms)) +
               cell(shown("%.3f", row.inclusive_ms)) + cell(shown("%.1f", row.calls)) +
               cell(row.work_share > 0 ? shown("%.1f%%", row.work_share * 100) : "") + "</section>";
    return out;
}

std::string profile_gpu_rml(const verdite::FrameProfile &profile, ProfiledFrames frames) {
    std::vector<double> total(profile.gpu_passes().size()), most(total.size());
    std::size_t known = 0;
    for (const ProfiledFrame *frame : frames) {
        known += frame->gpu_ns.empty() ? 0 : 1;
        for (std::size_t pass = 0; pass < frame->gpu_ns.size(); ++pass) {
            total[pass] += ms(frame->gpu_ns[pass]);
            most[pass] = std::max(most[pass], ms(frame->gpu_ns[pass]));
        }
    }
    if (known == 0)
        return rml::text("p", "The GPU's times are not known.");
    std::string out = "<columns><name>GPU pass</name><num>ms</num><num>most</num></columns>";
    for (std::size_t pass = 0; pass < total.size(); ++pass)
        out += "<section>" + rml::text("name", profile.gpu_passes()[pass]) +
               cell(shown("%.3f", total[pass] / static_cast<double>(known))) + cell(shown("%.3f", most[pass])) + "</section>";
    return out;
}

std::string profile_spikes_rml(ProfiledFrames frames, double threshold_ms) {
    std::string out;
    std::size_t found = 0;
    for (std::size_t i = frames.size(); i-- > 0;) {
        if (ms(frames[i]->work_ns()) <= threshold_ms || ++found > most_spikes)
            continue;
        out += rml::button("pick", std::to_string(frames[i]->number), shown("%.1f", ms(frames[i]->work_ns())));
    }
    return rml::text("p", std::to_string(found) + " past " + shown("%.1f ms", threshold_ms) + " of work" +
                              (found ? ", newest first:" : ".")) + out;
}

std::string profile_frame_text(const verdite::FrameProfile &profile, const ProfiledFrame &frame) {
    std::vector<std::size_t> order(frame.sections.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::erase_if(order, [&](std::size_t i) { return profile.sections()[i].kind == SectionKind::wait; });
    std::ranges::stable_sort(order, std::ranges::greater{}, [&](std::size_t i) { return frame.sections[i].self_ns; });
    std::string out = "Picture " + std::to_string(frame.number) + ": work " + shown("%.2f", ms(frame.work_ns())) + " of " +
                      shown("%.2f ms", ms(frame.total_ns));
    if (!frame.gpu_ns.empty())
        out += ", GPU " + shown("%.2f", ms(frame.gpu_total_ns()));
    for (std::size_t i = 0; i < std::min<std::size_t>(order.size(), 3); ++i)
        out += (i ? ", " : ".  ") + std::string(profile.sections()[order[i]].name) + " " +
               shown("%.2f", ms(frame.sections[order[i]].self_ns));
    return out;
}

void draw_profile_graph(Canvas &canvas, Area area, const verdite::FrameProfile &profile, ProfiledFrames frames,
                        const ProfileGraph &graph) {
    constexpr float mark_px = 4;
    canvas.rect(area, ground, Fill::Solid);
    const double most_ms = scale_ms(frames, graph);
    const Columns columns = columns_of(area, frames.size());
    for (std::size_t i = 0; i < columns.count; ++i) {
        const auto height = [&](const ProfiledFrame *frame) { return shown_ns(*frame, graph); };
        const ProfiledFrame &frame = *tallest(frames, columns, i, height);
        const Area column{area.x + columns.width_px * static_cast<float>(i), area.y, columns.width_px, area.height};
        draw_stack(canvas, column, profile, frame, most_ms, graph.with_waits);
        if (ms(frame.work_ns()) > graph.threshold_ms)
            canvas.rect({column.x, area.y, std::max(column.width, 3.0f), mark_px}, spike_mark, Fill::Solid);
        if (graph.marked == frame.number)
            canvas.rect({column.x - 1, area.y, column.width + 2, area.height}, picked_mark, Fill::Outline);
    }
    draw_level(canvas, area, sixtieth_ms, most_ms);
    if (graph.target_ms > 0 && std::abs(graph.target_ms - sixtieth_ms) > 0.1)
        draw_level(canvas, area, graph.target_ms, most_ms);
}

void draw_gpu_graph(Canvas &canvas, Area area, ProfiledFrames frames, const ProfileGraph &graph) {
    canvas.rect(area, ground, Fill::Solid);
    double most_ms = 0.1;
    for (const ProfiledFrame *frame : frames)
        most_ms = std::max(most_ms, ms(frame->gpu_total_ns()));
    constexpr double label_room = 1.6; // over the tallest
    const Columns columns = columns_of(area, frames.size());
    for (std::size_t i = 0; i < columns.count; ++i) {
        const ProfiledFrame &frame = *tallest(frames, columns, i, [](const ProfiledFrame *f) { return f->gpu_total_ns(); });
        const float height = static_cast<float>(ms(frame.gpu_total_ns()) / (most_ms * label_room)) * area.height;
        const float x = area.x + columns.width_px * static_cast<float>(i);
        canvas.rect({x, area.y + area.height - height, columns.width_px, height}, gpu_colour, Fill::Solid);
        if (graph.marked == frame.number)
            canvas.rect({x - 1, area.y, columns.width_px + 2, area.height}, picked_mark, Fill::Outline);
    }
    const float size_px = std::max(area.height * 0.28f, 9.0f);
    canvas.text({area.x + 4, area.y + 2}, "GPU, " + shown("%.2f ms at most", most_ms), ink, size_px, verdite::ui::Shadow::Drop);
}

const ProfiledFrame *profile_frame_at(Area area, ProfiledFrames frames, float x) {
    const Columns columns = columns_of(area, frames.size());
    if (columns.count == 0 || x < area.x || x >= area.x + area.width)
        return nullptr;
    const auto column = std::min(static_cast<std::size_t>((x - area.x) / columns.width_px), columns.count - 1);
    return tallest(frames, columns, column, [](const ProfiledFrame *frame) { return frame->work_ns(); });
}
} // namespace kf
