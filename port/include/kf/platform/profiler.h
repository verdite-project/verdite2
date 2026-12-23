#ifndef KF_PLATFORM_PROFILER_H
#define KF_PLATFORM_PROFILER_H

// The frame profiler: where each shown picture's time went (verdite/frame_profile.h),
// main's, on Shift+P. A frame is one picture shown, from the end of the last
// present to the end of its own, so a picture that also had an update of the
// world to run is a taller one than those between.
//
// It records while its panel is open, or while it is told to keep on; off, a
// scope costs a test of one flag. Only the game thread's time is seen: not the
// thread that batches faces, nor the one that writes files.
//
//     KF_PROFILE=1           records from the start, a summary on stdout every 5 s
//     KF_PROFILE=panel       opens the panel at the start
//     KF_PROFILE_OUT=<file>  records from the start, every frame into a CSV
//                            (scripts/profile_report.py reads it)
//     KF_PROFILE_SPIKE=<ms>  the work past which a frame is a spike
//
// Game thread.

#include <verdite/agent.h>
#include <verdite/frame_profile.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace kf {
struct PassTimes;

// What the port times. A new one is a line here and its row in profiler.cpp's table.
enum class ProfileSpot : std::uint8_t {
    outside_play, // the base before GAME's main loop runs: OPEN, END, the title, loading
    objects,
    player,
    creatures,
    effects,
    area,
    sound_and_disc,
    drawing,
    between_updates,
    events,
    sound,
    agent,
    draw_list,
    submit,
    interface,
    present,
    recorder,
    profiler,
    swap,
    sleep,
    count
};

// Times the block it is in as spot's. Not across a call that may leave the program
// (psx::program_abandon_for jumps past destructors).
class ProfileScope {
public:
    explicit ProfileScope(ProfileSpot spot);
    ~ProfileScope();
    ProfileScope(const ProfileScope &) = delete;
    ProfileScope &operator=(const ProfileScope &) = delete;

private:
    std::optional<verdite::FrameProfile::Open> opened_;
};

void profiler_start(const std::string &user_folder); // reads the environment
void profiler_stop();  // writes what the CSV still lacks

struct ProfilerSwitches {
    bool panel_open = false;
    bool keep_on = false; // while the panel is closed too
    bool paused = false;
    bool records() const { return (panel_open || keep_on) && !paused; }
};
ProfilerSwitches profiler_switches();
void profiler_set_switches(const ProfilerSwitches &wanted);
bool profiler_opens_at_start(); // KF_PROFILE=panel

float profiler_spike_ms(); // 0: worked out from the median
void profiler_set_spike_ms(float spike_ms);

const verdite::FrameProfile &profiler_frames();
void profiler_clear();
// Every frame kept, as a CSV in the captures folder. Its path, or why not.
struct ProfileSaved {
    std::string path;
    std::string problem; // empty when it was written
};
ProfileSaved profiler_save(const std::string &path);
ProfileSaved profiler_save_named_by_time();

// ---- the host's side
bool profiler_recording();
// The time the renderer waited for the GPU and the display inside the scope that is open.
void profiler_note_waited(std::uint64_t waited_ns);
void profiler_note_gpu(const std::vector<PassTimes> &times);
// The picture of this number was shown: its frame ends here.
void profiler_picture_shown(std::uint64_t number);
// A program was loaded, perhaps by a jump past open scopes.
void profiler_program_started();

std::vector<verdite::AgentCommand> profiler_commands();
} // namespace kf

#endif // KF_PLATFORM_PROFILER_H
