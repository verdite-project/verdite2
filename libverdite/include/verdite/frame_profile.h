#ifndef VERDITE_FRAME_PROFILE_H
#define VERDITE_FRAME_PROFILE_H
// Where each frame's time went, by named section, for the frames of the last
// few seconds. The program names its sections once, says which one its time
// belongs to when nothing narrower is open (the base: a stage of its main
// loop), opens narrower ones as they run, and marks where a frame ends.
//
// A section's self time leaves out what was opened inside it, so the self times
// of a frame add up to the frame. A section still open as a frame ends is split
// there. Times are any steady clock's nanoseconds, handed in, so it tests on its
// own; frames are numbered by the program, always upwards.
//
// One thread. Nothing here is worth calling while recording() is false.
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace verdite {

// What a section's time is. Waiting is not work: a frame's work is what is left
// without wait (sleeping until something is due) and swap (the GPU or the display).
enum class SectionKind : unsigned char { game, hook, runtime, swap, wait };
std::string_view section_kind_name(SectionKind kind); // "Game", ..., "Gpu" for swap, "Wait"

struct ProfileSection {
    std::string_view name; // outlives the profile
    SectionKind kind;
};

struct SectionTime {
    std::uint64_t self_ns = 0;
    std::uint64_t inclusive_ns = 0; // a section inside itself counts once
    std::uint32_t calls = 0;        // one open since an earlier frame counts in each
};

struct ProfiledFrame {
    std::uint64_t number = 0;
    std::uint64_t start_ns = 0, total_ns = 0;
    std::uint64_t swap_ns = 0, wait_ns = 0;
    std::vector<SectionTime> sections;  // by section
    std::vector<std::uint64_t> gpu_ns;  // by GPU pass; empty until it is known
    std::uint64_t work_ns() const { return total_ns - swap_ns - wait_ns; }
    std::uint64_t gpu_total_ns() const;
};

class FrameProfile {
  public:
    // The first section is the base until another is set. Keeps most_frames.
    FrameProfile(std::span<const ProfileSection> sections, std::span<const std::string_view> gpu_passes,
                 std::size_t most_frames);

    // Recording begins with the first whole frame: the one under way is dropped.
    void start(std::uint64_t now_ns);
    void stop(); // the frames recorded stay
    bool recording() const { return recording_; }

    void set_base(std::size_t section, std::uint64_t now_ns);
    // Opened sections nest. What open returns closes its section, and any left
    // open inside it; one from before a stop or a close_all closes nothing.
    struct Open {
        std::uint32_t session = 0;
        std::size_t depth = 0;
    };
    [[nodiscard]] Open open(std::size_t section, std::uint64_t now_ns);
    void close(Open opened, std::uint64_t now_ns);
    void close_all(std::uint64_t now_ns);
    // Of the running section's own time in this frame, ns (at most all of it) were section's.
    void charge(std::size_t section, std::uint64_t ns, std::uint64_t now_ns);

    void end_frame(std::uint64_t number, std::uint64_t now_ns);
    // The GPU's time for a frame, by pass, known some frames later.
    void set_gpu_times(std::uint64_t number, std::span<const std::uint64_t> pass_ns);
    void clear();

    const std::deque<ProfiledFrame> &frames() const { return frames_; } // oldest first
    const ProfiledFrame *frame(std::uint64_t number) const;
    const std::vector<ProfileSection> &sections() const { return sections_; }
    const std::vector<std::string_view> &gpu_passes() const { return gpu_passes_; }

  private:
    struct Running {
        std::size_t section;
        std::uint64_t opened_ns; // or the frame's start, if later
        bool outermost;          // no other of its section is open
    };
    void count_running(std::uint64_t now_ns);
    void close_top(std::uint64_t now_ns);
    void begin_frame(std::uint64_t now_ns);

    std::vector<ProfileSection> sections_;
    std::vector<std::string_view> gpu_passes_;
    std::size_t most_frames_;
    std::deque<ProfiledFrame> frames_;
    ProfiledFrame current_;
    std::vector<Running> open_;     // the innermost last
    std::vector<std::uint32_t> open_count_; // by section
    std::size_t base_ = 0;
    std::uint64_t counted_ns_ = 0;  // the running section has its time up to here
    std::uint32_t session_ = 0;
    bool recording_ = false;
    bool whole_ = false;            // the frame under way was recorded from its start
};

// ---- What a stretch of frames says. Times in milliseconds.

// The last frames that together cover window_ns, newest last.
// Valid until the next frame ends.
std::vector<const ProfiledFrame *> frames_within(const FrameProfile &profile, std::uint64_t window_ns);

struct ProfileSummary {
    std::size_t frames = 0;
    double per_second = 0;
    double frame_average_ms = 0, frame_median_ms = 0, frame_p99_ms = 0, frame_most_ms = 0;
    double work_average_ms = 0, work_median_ms = 0, work_p99_ms = 0, work_most_ms = 0;
    double swap_average_ms = 0, wait_average_ms = 0;
    double gpu_average_ms = 0;               // over the frames whose GPU time is known
    std::vector<double> gpu_pass_average_ms; // likewise; empty when none is
};
ProfileSummary profile_summary(std::span<const ProfiledFrame *const> frames);

struct SectionSummary {
    std::size_t section = 0;
    double self_ms = 0, inclusive_ms = 0, calls = 0; // a frame
    double self_most_ms = 0;                         // in one frame
    double work_share = 0; // 0 to 1 of all the work; 0 for a wait or a swap
};
// The sections that ran, the most self time first.
std::vector<SectionSummary> section_summaries(const FrameProfile &profile,
                                              std::span<const ProfiledFrame *const> frames);

// The work past which a frame is a spike: wanted_ms, or for 0 twice the median and 2 ms.
double spike_threshold_ms(const ProfileSummary &summary, double wanted_ms);

// main's profile format, which scripts/profile_report.py reads: a row for each
// section that ran in each frame numbered from first to last, then the frame's
// own rows (frame.total and gpu.*, group Frame).
inline constexpr std::string_view profile_csv_header = "frame,time_ms,section,group,self_ms,incl_ms,calls\n";
std::string profile_csv(const FrameProfile &profile, std::uint64_t first, std::uint64_t last);

} // namespace verdite

#endif // VERDITE_FRAME_PROFILE_H
