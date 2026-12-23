#include <kf/platform/flash_recorder.h>

#include "capture_files.h"
#include "picture_writer.h"

#include <kf/platform/game_bridge.h>
#include <kf/platform/interface.h>
#include <kf/platform/save_states.h>
#include <kf/renderer/frontend.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>
#include <system_error>
#include <utility>

namespace kf {
namespace {
constexpr float kept_seconds = 2;
constexpr std::uint64_t ns_per_second = 1'000'000'000;
constexpr double ns_per_ms = 1e6;
constexpr std::uint64_t measured_over_ns = ns_per_second;
// A new rate may mean a new ring, which forgets the pictures.
constexpr std::uint64_t rate_stays_ns = 10 * ns_per_second;
constexpr std::size_t most_noted = 2048; // no ring holds more

// A press of F8 being written out.
struct Recording {
    std::filesystem::path folder;
    std::vector<std::uint64_t> numbers; // oldest first
    std::size_t next = 0;               // of them, to be read
    std::string notes;
    double seconds = 0;
    std::unique_ptr<PictureWriter> writer;
};

struct Recorder {
    bool on = false;
    std::filesystem::path captures;
    int set_rate = 60; // pictures a second; 0: measured
    PictureRecording asked;
    std::uint64_t asked_ns = 0;
    std::uint64_t counted_since_ns = 0; // of the measured rate
    int counted = 0;
    std::deque<ShownPicture> shown; // the last, oldest first
    std::optional<Recording> recording;
    std::string last_folder, last_message;
};
Recorder recorder;

void say(const std::string &text) {
    recorder.last_message = text;
    std::printf("kf2: flash recorder: %s\n", text.c_str());
    std::fflush(stdout);
    verdite::agent_note("{\"flash\":" + verdite::json_quote(text) + "}");
    interface_notice(text);
}

void ask_for_rate(int pictures_per_second, std::uint64_t now_ns) {
    recorder.asked = {kept_seconds, pictures_per_second};
    recorder.asked_ns = now_ns;
    renderer_record_pictures(recorder.asked);
}

// With no rate set, the ring follows the pictures that are shown.
void measure_rate(std::uint64_t now_ns) {
    ++recorder.counted;
    const std::uint64_t passed_ns = now_ns - recorder.counted_since_ns;
    if (passed_ns < measured_over_ns)
        return;
    const auto rate = static_cast<int>(static_cast<std::uint64_t>(recorder.counted) * ns_per_second / passed_ns);
    recorder.counted = 0;
    recorder.counted_since_ns = now_ns;
    if (recorder.set_rate == 0 && (recorder.asked_ns == 0 || now_ns - recorder.asked_ns >= rate_stays_ns))
        ask_for_rate(rate, now_ns);
}

const ShownPicture *shown_as(std::uint64_t number) {
    const auto at = std::ranges::lower_bound(recorder.shown, number, {}, &ShownPicture::number);
    return at != recorder.shown.end() && at->number == number ? &*at : nullptr;
}

std::string file_name(std::size_t index) {
    std::array<char, 24> name{};
    std::snprintf(name.data(), name.size(), "%04zu.png", index);
    return name.data();
}

std::string notes_heading() {
    std::array<char, 200> where{};
    const KfGamePlayer player = kf_game_player();
    if (player.in_area)
        std::snprintf(where.data(), where.size(), "# area %d, at %d %d %d, yaw %d, pitch %d\n", player.region, player.x,
                      player.y, player.z, player.yaw, player.pitch);
    return "# King's Field II, the last pictures shown, oldest first. scripts/flash_find.py <this folder> finds the odd ones.\n"
           "# slot0.state is the game just after: copy it over one in the user folder's states/ and press F4,\n"
           "# or start with KF_STATES_DIR=<this folder> KF_STATE_LOAD=0.\n# drawn by " +
           renderer_description() + "\n" + where.data() +
           "# file picture update ms_since_update seconds_before_last\n";
}

std::string note_of(std::size_t index, const ShownPicture &picture, const ShownPicture &last) {
    std::array<char, 160> line{};
    std::snprintf(line.data(), line.size(), "%s %llu %llu %.2f %.4f\n", file_name(index).c_str(),
                  static_cast<unsigned long long>(picture.number), static_cast<unsigned long long>(picture.update),
                  static_cast<double>(picture.shown_ns - picture.update_ns) / ns_per_ms,
                  static_cast<double>(last.shown_ns - picture.shown_ns) / static_cast<double>(ns_per_second));
    return line.data();
}

std::string seconds_text(double seconds) {
    std::array<char, 24> text{};
    std::snprintf(text.data(), text.size(), "%.1f s", seconds);
    return text.data();
}

// The next picture out of the ring, to the writer.
void read_next(Recording &recording) {
    const std::uint64_t number = recording.numbers[recording.next];
    if (std::optional<Image> picture = renderer_read_recorded(number)) {
        if (const ShownPicture *shown = shown_as(number), *last = shown_as(recording.numbers.back()); shown && last)
            recording.notes += note_of(recording.next, *shown, *last);
        recording.writer->add(file_name(recording.next), std::move(*picture));
    }
    if (++recording.next < recording.numbers.size())
        return;
    renderer_resume_recording();
    recording.writer->finish(recording.notes);
}

void tell_result(const Recording &recording, const PictureWriter::Result &result) {
    if (!result.problem.empty()) {
        say("The recording was not finished: " + result.problem);
        return;
    }
    say("Wrote the last " + seconds_text(recording.seconds) + ", " + std::to_string(result.pictures) + " pictures, to captures/" +
        recording.folder.filename().string());
    std::printf("kf2: flash recorder: %s\n", recording.folder.string().c_str());
}

std::string do_flash(verdite::AgentArgs args) {
    if (args.empty())
        flash_recorder_key();
    else if (args[0] != "state")
        return verdite::json_error("flash [state]");
    return verdite::json_ok("flash", std::string(",\"writing\":") + (recorder.recording ? "true" : "false") +
                                         ",\"folder\":" + verdite::json_quote(recorder.last_folder) +
                                         ",\"message\":" + verdite::json_quote(recorder.last_message));
}
} // namespace

void flash_recorder_start(const std::string &user_folder) {
    const char *off = std::getenv("KF_FLASH_RECORDER");
    recorder.on = !off || std::string_view(off) != "0";
    recorder.captures = captures_folder(user_folder);
    if (recorder.on)
        ask_for_rate(std::max(recorder.set_rate, 1), 0);
}

void flash_recorder_stop() {
    if (recorder.recording && recorder.recording->next < recorder.recording->numbers.size())
        recorder.recording->writer->finish(recorder.recording->notes);
    recorder = {}; // the writer is waited for
}

void flash_recorder_set_rate(int pictures_per_second) {
    if (pictures_per_second == recorder.set_rate)
        return;
    recorder.set_rate = pictures_per_second;
    recorder.asked_ns = 0; // a measured one is taken at once
    if (recorder.on && pictures_per_second > 0)
        ask_for_rate(pictures_per_second, 0);
}

void flash_recorder_shown(const ShownPicture &picture) {
    if (!recorder.on)
        return;
    measure_rate(picture.shown_ns);
    if (recorder.recording && recorder.recording->next < recorder.recording->numbers.size())
        return; // the ring is held, and the notes of what it holds are still to be read
    recorder.shown.push_back(picture);
    if (recorder.shown.size() > most_noted)
        recorder.shown.pop_front();
}

void flash_recorder_key() {
    if (!recorder.on) {
        say("The flash recorder is off (KF_FLASH_RECORDER=0).");
        return;
    }
    if (recorder.recording) {
        say("The last recording is still being written.");
        return;
    }
    std::vector<std::uint64_t> numbers = renderer_hold_recorded();
    if (numbers.empty()) {
        renderer_resume_recording();
        say("There are no pictures to write yet.");
        return;
    }
    Recording recording;
    recording.folder = recorder.captures / ("flash_" + std::to_string(numbers.back()) + "_" + capture_time());
    std::error_code error;
    std::filesystem::create_directories(recording.folder, error);
    if (error) {
        renderer_resume_recording();
        say("The recording's folder could not be made: " + error.message());
        return;
    }
    const ShownPicture *first = shown_as(numbers.front()), *last = shown_as(numbers.back());
    recording.seconds = first && last ? static_cast<double>(last->shown_ns - first->shown_ns) / static_cast<double>(ns_per_second) : 0;
    recording.notes = notes_heading();
    recording.writer = std::make_unique<PictureWriter>(recording.folder);
    recording.numbers = std::move(numbers);
    recorder.last_folder = recording.folder.string();
    save_states_request_file(recording.folder / "slot0.state");
    say("Writing the last " + std::to_string(recording.numbers.size()) + " pictures.");
    recorder.recording = std::move(recording);
}

void flash_recorder_poll() {
    if (!recorder.recording)
        return;
    Recording &recording = *recorder.recording;
    if (recording.next < recording.numbers.size()) {
        if (recording.writer->has_room())
            read_next(recording);
        return;
    }
    if (const auto result = recording.writer->result()) {
        tell_result(recording, *result);
        recorder.recording.reset();
    }
}

std::vector<verdite::AgentCommand> flash_recorder_commands() {
    return {{"flash",
             "flash [state] - write out the last pictures shown, as F8 does; flash state says whether it is still "
             "writing, and where",
             do_flash}};
}
} // namespace kf
