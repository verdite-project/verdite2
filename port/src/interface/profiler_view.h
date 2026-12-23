#ifndef KF_INTERFACE_PROFILER_VIEW_H
#define KF_INTERFACE_PROFILER_VIEW_H

// What the profiler's panel shows of the frames recorded: its texts and tables
// as RML, and its two graphs on a canvas. The panel itself is profiler_panel.h.

#include <verdite/frame_profile.h>
#include <verdite/ui_canvas.h>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace kf {
using ProfiledFrames = std::span<const verdite::ProfiledFrame *const>;

enum class ProfileSort : unsigned char { self, most, inclusive, calls, name, count };

std::string profile_summary_rml(const verdite::ProfileSummary &summary);
std::string profile_legend_rml();
// A heading that sorts by each column (data-action "sort"), and a row a section.
std::string profile_table_rml(const verdite::FrameProfile &profile, ProfiledFrames frames, ProfileSort sort);
// The GPU's passes; says so when their times are not known.
std::string profile_gpu_rml(const verdite::FrameProfile &profile, ProfiledFrames frames);
// The frames whose work is past the threshold, newest first, each to press (data-action "pick").
std::string profile_spikes_rml(ProfiledFrames frames, double threshold_ms);
// One frame in a line: its times and its three largest sections.
std::string profile_frame_text(const verdite::FrameProfile &profile, const verdite::ProfiledFrame &frame);

struct ProfileGraph {
    double threshold_ms = 0;  // past it a frame has the spike's mark
    double target_ms = 0;     // the frame rate's period; 0: uncapped
    bool with_waits = false;
    bool fits_tallest = false; // else the scale stays at twice the longer line's
    std::optional<std::uint64_t> marked; // the frame pointed at or picked
};
// A column a frame, stacked by what the time is; the CPU's, then the GPU's below.
// Where there are more frames than columns, a column is its tallest frame.
void draw_profile_graph(verdite::ui::Canvas &canvas, verdite::ui::Area area, const verdite::FrameProfile &profile,
                        ProfiledFrames frames, const ProfileGraph &graph);
void draw_gpu_graph(verdite::ui::Canvas &canvas, verdite::ui::Area area, ProfiledFrames frames, const ProfileGraph &graph);
// The frame under x in either graph; none beside them.
const verdite::ProfiledFrame *profile_frame_at(verdite::ui::Area area, ProfiledFrames frames, float x);
} // namespace kf

#endif // KF_INTERFACE_PROFILER_VIEW_H
