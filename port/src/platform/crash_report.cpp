#include <kf/platform/crash_report.h>

#include "crash_handler.h"

#include <algorithm>
#include <array>
#include <csignal>
#include <cstdio>
#include <cstring>

namespace kf {
namespace {
constexpr std::size_t state_capacity = 512;

// Written by the game thread, read by the handler: one buffer is filled while
// the other is published, so the handler always reads a whole text.
std::array<std::array<char, state_capacity>, 2> state_texts{};
volatile std::sig_atomic_t published = 0;
std::string version_line; // set at install, before any crash can be reported
std::array<char, 32> program_name{"PSX.EXE"};
KfGamePlayer last_player{};

void publish_state() {
    const int next = 1 - published;
    const std::size_t used = version_line.copy(state_texts[next].data(), state_capacity / 2);
    crash_state_text(state_texts[next].data() + used, state_capacity - used, program_name.data(), last_player);
    published = next;
}
} // namespace

std::size_t crash_state_text(char *buffer, std::size_t capacity, std::string_view program, const KfGamePlayer &player) {
    if (capacity == 0)
        return 0;
    const int length =
        player.in_area
            ? std::snprintf(buffer, capacity,
                            "program: %.*s\nregion: %d\nposition: %d %d %d\nhp: %d/%d\nmp: %d/%d\nyaw: %d pitch: %d\n",
                            static_cast<int>(program.size()), program.data(), player.region, player.x, player.y,
                            player.z, player.hp, player.max_hp, player.mp, player.max_mp, player.yaw, player.pitch)
            : std::snprintf(buffer, capacity, "program: %.*s\nno area loaded\n", static_cast<int>(program.size()),
                            program.data());
    return length < 0 ? 0 : std::min(static_cast<std::size_t>(length), capacity - 1);
}

void crash_report_install(const std::string &directory, std::string_view version) {
#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
    return; // the sanitizers report crashes with more than this would
#endif
#endif
    version_line = "version: " + std::string(version) + "\n";
    publish_state();
    crash_handler_install(directory);
}

const char *crash_state_ready() { return state_texts[published].data(); }

void crash_report_note_program(std::string_view program) {
    const std::size_t length = std::min(program.size(), program_name.size() - 1);
    std::memcpy(program_name.data(), program.data(), length);
    program_name[length] = '\0';
    last_player = {};
    publish_state();
}

void crash_report_note_player(const KfGamePlayer &player) {
    last_player = player;
    publish_state();
}
} // namespace kf
