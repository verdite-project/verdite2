#include <kf/platform/profiler.h>

#include "capture_files.h"

#include <kf/platform/game_hooks.h>
#include <kf/renderer/frontend.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string_view>
#include <system_error>
#include <utility>

namespace kf {
namespace {
using verdite::ProfileSection;
using verdite::SectionKind;

// By ProfileSpot.
constexpr std::array<ProfileSection, static_cast<std::size_t>(ProfileSpot::count)> sections = {{
    {"outside play", SectionKind::game},
    {"map objects", SectionKind::game},
    {"player and menus", SectionKind::game},
    {"creatures", SectionKind::game},
    {"effects and projectiles", SectionKind::game},
    {"area script and loader", SectionKind::game},
    {"listener and disc", SectionKind::game},
    {"drawing the world", SectionKind::game},
    {"port: between updates", SectionKind::hook},
    {"window events", SectionKind::runtime},
    {"sound mixing", SectionKind::runtime},
    {"agent", SectionKind::runtime},
    {"draw list", SectionKind::runtime},
    {"handing over the picture", SectionKind::runtime},
    {"interface", SectionKind::runtime},
    {"present", SectionKind::runtime},
    {"flash recorder", SectionKind::runtime},
    {"profiler", SectionKind::runtime},
    {"GPU and display", SectionKind::swap},
    {"until the next picture", SectionKind::wait},
}};
// By GpuPass.
constexpr std::array<std::string_view, static_cast<std::size_t>(GpuPass::count)> gpu_passes = {
    "surfaces", "occlusion", "mirror", "world", "picture", "interface", "recorder"};

constexpr std::size_t most_frames = 4096; // 12 s at 340 a second
constexpr std::uint64_t ns_per_second = 1'000'000'000;
constexpr std::uint64_t console_summary_ns = 5 * ns_per_second;
constexpr std::uint64_t csv_written_every = 120; // frames
constexpr std::uint64_t gpu_times_within = 8;    // frames: a row written has its GPU times

struct FileClose {
    void operator()(std::FILE *file) const { std::fclose(file); } // write_csv flushed and looked
};

struct Profiler {
    verdite::FrameProfile frames{sections, gpu_passes, most_frames};
    ProfilerSwitches switches;
    float spike_ms = 0;
    bool panel_at_start = false;
    bool to_console = false;
    std::uint64_t console_ns = 0; // when the last summary was printed
    std::filesystem::path captures;
    std::unique_ptr<std::FILE, FileClose> csv; // KF_PROFILE_OUT
    std::uint64_t csv_next = 0;                // the first frame it lacks
};
Profiler profiler;

std::uint64_t now_ns() {
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

constexpr std::size_t section_of(ProfileSpot spot) { return static_cast<std::size_t>(spot); }

void write_csv(std::uint64_t last) {
    if (!profiler.csv || last < profiler.csv_next)
        return;
    const std::string rows = verdite::profile_csv(profiler.frames, profiler.csv_next, last);
    profiler.csv_next = last + 1;
    if (std::fwrite(rows.data(), 1, rows.size(), profiler.csv.get()) == rows.size() && std::fflush(profiler.csv.get()) == 0)
        return;
    std::fprintf(stderr, "kf2: KF_PROFILE_OUT could not be written: it ends here\n");
    profiler.csv.reset();
}

void open_csv(const char *path) {
    profiler.csv.reset(std::fopen(path, "w"));
    if (!profiler.csv) {
        std::fprintf(stderr, "kf2: KF_PROFILE_OUT: %s cannot be written\n", path);
        return;
    }
    std::fwrite(verdite::profile_csv_header.data(), 1, verdite::profile_csv_header.size(), profiler.csv.get());
    profiler.switches.keep_on = true;
}

void print_summary() {
    constexpr std::size_t most_sections = 5;
    const auto frames = verdite::frames_within(profiler.frames, console_summary_ns);
    const verdite::ProfileSummary summary = verdite::profile_summary(frames);
    std::printf("kf2: profile: %.1f fps, work %.2f ms (median %.2f, p99 %.2f, most %.2f), GPU and display %.2f, waiting %.2f, "
                "GPU %.2f\n",
                summary.per_second, summary.work_average_ms, summary.work_median_ms, summary.work_p99_ms,
                summary.work_most_ms, summary.swap_average_ms, summary.wait_average_ms, summary.gpu_average_ms);
    std::size_t printed = 0;
    for (const verdite::SectionSummary &row : verdite::section_summaries(profiler.frames, frames)) {
        if (row.work_share <= 0 || ++printed > most_sections)
            continue;
        const std::string_view name = sections[row.section].name;
        std::printf("kf2: profile:   %6.3f ms %3.0f%%  %.*s\n", row.self_ms, row.work_share * 100,
                    static_cast<int>(name.size()), name.data());
    }
    std::fflush(stdout);
}

std::string number_text(double value) {
    std::array<char, 40> text{};
    std::snprintf(text.data(), text.size(), "%.4f", value);
    return text.data();
}

std::string summary_json() {
    const auto frames = verdite::frames_within(profiler.frames, console_summary_ns);
    const verdite::ProfileSummary summary = verdite::profile_summary(frames);
    std::string rows, passes;
    for (const verdite::SectionSummary &row : verdite::section_summaries(profiler.frames, frames))
        rows += (rows.empty() ? "[" : ",[") + verdite::json_quote(sections[row.section].name) + "," + number_text(row.self_ms) +
                "," + number_text(row.self_most_ms) + "," + number_text(row.calls) + "]";
    for (std::size_t i = 0; i < summary.gpu_pass_average_ms.size(); ++i)
        passes += (i ? "," : "") + verdite::json_quote(gpu_passes[i]) + ":" + number_text(summary.gpu_pass_average_ms[i]);
    return ",\"recording\":" + std::string(profiler.frames.recording() ? "true" : "false") +
           ",\"frames\":" + std::to_string(summary.frames) + ",\"fps\":" + number_text(summary.per_second) +
           ",\"workMs\":" + number_text(summary.work_average_ms) + ",\"workMedianMs\":" + number_text(summary.work_median_ms) +
           ",\"workP99Ms\":" + number_text(summary.work_p99_ms) + ",\"workMostMs\":" + number_text(summary.work_most_ms) +
           ",\"swapMs\":" + number_text(summary.swap_average_ms) + ",\"waitMs\":" + number_text(summary.wait_average_ms) +
           ",\"gpuMs\":{" + passes + "},\"selfMostCalls\":[" + rows + "]";
}

std::string do_profile(verdite::AgentArgs args) {
    ProfilerSwitches wanted = profiler.switches;
    if (args.empty())
        return verdite::json_ok("profile", summary_json());
    if (args[0] == "save" && args.size() == 2) {
        const ProfileSaved saved = profiler_save(args[1]);
        return saved.problem.empty() ? verdite::json_ok("profile", ",\"path\":" + verdite::json_quote(saved.path))
                                     : verdite::json_error(saved.problem);
    }
    if (args.size() != 1 || (args[0] != "on" && args[0] != "off" && args[0] != "clear"))
        return verdite::json_error("profile [on|off|clear|save <path.csv>]");
    if (args[0] == "clear")
        profiler_clear();
    else
        wanted.keep_on = args[0] == "on";
    profiler_set_switches(wanted);
    return verdite::json_ok("profile");
}
} // namespace

ProfileScope::ProfileScope(ProfileSpot spot) {
    if (profiler.frames.recording())
        opened_ = profiler.frames.open(section_of(spot), now_ns());
}

ProfileScope::~ProfileScope() {
    if (opened_)
        profiler.frames.close(*opened_, now_ns());
}

void profiler_start(const std::string &user_folder) {
    profiler.captures = captures_folder(user_folder);
    const char *asked = std::getenv("KF_PROFILE"), *out = std::getenv("KF_PROFILE_OUT"), *spike = std::getenv("KF_PROFILE_SPIKE");
    const std::string_view mode = asked ? asked : "";
    profiler.panel_at_start = mode == "panel";
    profiler.to_console = mode == "1";
    profiler.switches.keep_on = profiler.to_console;
    if (spike)
        profiler_set_spike_ms(std::strtof(spike, nullptr));
    if (out && *out)
        open_csv(out);
    profiler_set_switches(profiler.switches);
}

void profiler_stop() {
    if (!profiler.frames.frames().empty())
        write_csv(profiler.frames.frames().back().number);
    profiler.csv.reset();
    profiler.frames.stop();
}

ProfilerSwitches profiler_switches() { return profiler.switches; }

void profiler_set_switches(const ProfilerSwitches &wanted) {
    profiler.switches = wanted;
    if (wanted.records())
        profiler.frames.start(now_ns());
    else
        profiler.frames.stop();
}

bool profiler_opens_at_start() { return profiler.panel_at_start; }
float profiler_spike_ms() { return profiler.spike_ms; }
void profiler_set_spike_ms(float spike_ms) { profiler.spike_ms = spike_ms > 0 ? std::min(spike_ms, 1000.0f) : 0; }
const verdite::FrameProfile &profiler_frames() { return profiler.frames; }

void profiler_clear() {
    if (!profiler.frames.frames().empty())
        write_csv(profiler.frames.frames().back().number);
    profiler.frames.clear();
}

ProfileSaved profiler_save(const std::string &path) {
    const auto &frames = profiler.frames.frames();
    if (frames.empty())
        return {path, "There are no frames to save."};
    const std::string rows =
        std::string(verdite::profile_csv_header) + verdite::profile_csv(profiler.frames, 0, frames.back().number);
    std::FILE *file = std::fopen(path.c_str(), "w");
    if (!file)
        return {path, path + " could not be made."};
    const bool written = std::fwrite(rows.data(), 1, rows.size(), file) == rows.size();
    if (std::fclose(file) != 0 || !written)
        return {path, path + " could not be written."};
    return {path, ""};
}

ProfileSaved profiler_save_named_by_time() {
    std::error_code error;
    std::filesystem::create_directories(profiler.captures, error);
    if (error)
        return {"", "The captures folder could not be made: " + error.message()};
    return profiler_save((profiler.captures / ("profile_" + capture_time() + ".csv")).string());
}

bool profiler_recording() { return profiler.frames.recording(); }

void profiler_note_waited(std::uint64_t waited_ns) {
    if (profiler.frames.recording())
        profiler.frames.charge(section_of(ProfileSpot::swap), waited_ns, now_ns());
}

void profiler_note_gpu(const std::vector<PassTimes> &times) {
    for (const PassTimes &frame : times)
        profiler.frames.set_gpu_times(frame.number, frame.ns);
}

void profiler_picture_shown(std::uint64_t number) {
    if (!profiler.frames.recording())
        return;
    const std::uint64_t now = now_ns();
    profiler.frames.end_frame(number, now);
    const ProfileScope scope(ProfileSpot::profiler);
    if (profiler.csv && number >= profiler.csv_next + csv_written_every)
        write_csv(number - gpu_times_within);
    if (profiler.to_console && now - profiler.console_ns >= console_summary_ns) {
        if (profiler.console_ns != 0)
            print_summary();
        profiler.console_ns = now;
    }
}

void profiler_program_started() {
    const std::uint64_t now = now_ns();
    profiler.frames.close_all(now);
    profiler.frames.set_base(section_of(ProfileSpot::outside_play), now);
}

std::vector<verdite::AgentCommand> profiler_commands() {
    return {{"profile",
             "profile [on|off|clear|save <path.csv>] - where the last 5 s of frames went, in ms a frame; sections as "
             "[name, self, most in one frame, calls]",
             do_profile}};
}
} // namespace kf

// Game thread: GAME's main loop, seven times an update.
extern "C" void kf_hook_stage(enum KfStage stage) {
    using namespace kf;
    static_assert(static_cast<int>(ProfileSpot::drawing) - static_cast<int>(ProfileSpot::objects) ==
                  static_cast<int>(KF_STAGE_DRAWING) - static_cast<int>(KF_STAGE_OBJECTS));
    if (profiler.frames.recording())
        profiler.frames.set_base(section_of(ProfileSpot::objects) + static_cast<std::size_t>(stage), now_ns());
}
