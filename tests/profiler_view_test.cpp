// Unit tests for what the profiler's panel shows (port/src/interface/profiler_view.h).
#include "profiler_view.h"

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <array>

using namespace kf;

namespace {
constexpr std::array<verdite::ProfileSection, 3> sections = {{{"zebras & co", verdite::SectionKind::game},
                                                              {"apples", verdite::SectionKind::runtime},
                                                              {"idle", verdite::SectionKind::wait}}};
constexpr std::array<std::string_view, 1> passes = {"world"};
constexpr std::uint64_t ms = 1'000'000;

// Frame n + 1 has works_ms[n] of the first section, 1 ms of the second and 2 of idle.
verdite::FrameProfile profile_of(std::initializer_list<std::uint64_t> works_ms) {
    verdite::FrameProfile profile(sections, passes, 100);
    profile.start(0);
    profile.end_frame(0, 0);
    std::uint64_t now = 0, number = 0;
    for (const std::uint64_t work : works_ms) {
        now += work * ms;
        for (const std::size_t section : {1u, 2u}) {
            const auto opened = profile.open(section, now);
            now += section * ms;
            profile.close(opened, now);
        }
        profile.end_frame(++number, now);
    }
    return profile;
}
} // namespace

TEST_CASE("the table is escaped, and sorted by the column chosen") {
    const auto profile = profile_of({5, 5});
    const auto frames = verdite::frames_within(profile, 1000 * ms);
    const std::string by_self = profile_table_rml(profile, frames, ProfileSort::self);
    CHECK(by_self.find("zebras &amp; co") != std::string::npos);
    CHECK(by_self.find("zebras") < by_self.find("apples"));
    CHECK(by_self.find("5.000") != std::string::npos);
    CHECK(by_self.find("83.3%") != std::string::npos);
    const std::string by_name = profile_table_rml(profile, frames, ProfileSort::name);
    CHECK(by_name.find("apples") < by_name.find("zebras"));
}

TEST_CASE("spikes are the frames past the threshold, newest first") {
    const auto profile = profile_of({3, 30, 3, 40});
    const auto frames = verdite::frames_within(profile, 1000 * ms);
    const std::string spikes = profile_spikes_rml(frames, 10);
    CHECK(spikes.find("2 past 10.0 ms") != std::string::npos);
    CHECK(spikes.find("data-value=\"4\"") < spikes.find("data-value=\"2\""));
    CHECK(spikes.find("data-value=\"3\"") == std::string::npos);
}

TEST_CASE("the GPU's times, known and not") {
    auto profile = profile_of({3});
    CHECK(profile_gpu_rml(profile, verdite::frames_within(profile, ms)).find("not known") != std::string::npos);
    const std::array<std::uint64_t, 1> gpu = {2 * ms};
    profile.set_gpu_times(1, gpu);
    CHECK(profile_gpu_rml(profile, verdite::frames_within(profile, ms)).find("2.000") != std::string::npos);
}

TEST_CASE("a place in the graph is a frame, the most work where they share a column") {
    const auto profile = profile_of({3, 4, 5, 6});
    const auto frames = verdite::frames_within(profile, 1000 * ms);
    const verdite::ui::Area wide{100, 0, 40, 10};
    REQUIRE(profile_frame_at(wide, frames, 100));
    CHECK(profile_frame_at(wide, frames, 100)->number == 1);
    CHECK(profile_frame_at(wide, frames, 139.9f)->number == 4);
    CHECK(profile_frame_at(wide, frames, 99) == nullptr);
    CHECK(profile_frame_at(wide, frames, 140) == nullptr);
    const verdite::ui::Area narrow{0, 0, 4, 10}; // two columns
    CHECK(profile_frame_at(narrow, frames, 0)->number == 2);
    CHECK(profile_frame_at(narrow, frames, 3)->number == 4);
    CHECK(profile_frame_at(wide, {}, 110) == nullptr);
}
