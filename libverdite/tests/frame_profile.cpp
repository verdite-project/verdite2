#include <verdite/frame_profile.h>

#include <doctest/doctest.h>

#include <array>

using namespace verdite;

namespace {
enum Section : std::size_t { base, player, present, swap, sleep };
constexpr std::array<ProfileSection, 5> sections = {{{"base", SectionKind::game},
                                                     {"player", SectionKind::game},
                                                     {"present", SectionKind::runtime},
                                                     {"swap", SectionKind::swap},
                                                     {"sleep", SectionKind::wait}}};
constexpr std::array<std::string_view, 2> passes = {"world", "interface"};
constexpr std::uint64_t ms = 1'000'000;

// A profile past the frame its start fell in: the next begins at start_ns.
FrameProfile recording_from(std::uint64_t start_ns, std::size_t most_frames = 100) {
    FrameProfile profile(sections, passes, most_frames);
    profile.start(0);
    profile.end_frame(1, start_ns);
    return profile;
}

std::uint64_t self_total(const ProfiledFrame &frame) {
    std::uint64_t total = 0;
    for (const SectionTime &time : frame.sections)
        total += time.self_ns;
    return total;
}
} // namespace

TEST_CASE("the frame that recording began in is dropped") {
    const FrameProfile profile = recording_from(5);
    CHECK(profile.frames().empty());
    CHECK(profile.recording());
}

TEST_CASE("self times leave out what is inside, and add up to the frame") {
    FrameProfile profile = recording_from(100);
    profile.set_base(player, 110);
    const auto outer = profile.open(present, 130);
    const auto inner = profile.open(sleep, 140);
    profile.close(inner, 170);
    profile.close(outer, 180);
    profile.end_frame(2, 200);
    REQUIRE(profile.frames().size() == 1);
    const ProfiledFrame &frame = profile.frames().front();
    CHECK(frame.sections[base].self_ns == 10);
    CHECK(frame.sections[player].self_ns == 20 + 20);
    CHECK(frame.sections[present].self_ns == 10 + 10);
    CHECK(frame.sections[present].inclusive_ns == 50);
    CHECK(frame.sections[sleep].self_ns == 30);
    CHECK(frame.wait_ns == 30);
    CHECK(frame.work_ns() == 70);
    CHECK(self_total(frame) == frame.total_ns);
}

TEST_CASE("an open section is split where the frame ends") {
    FrameProfile profile = recording_from(0);
    const auto opened = profile.open(present, 10);
    profile.end_frame(2, 50);
    profile.close(opened, 70);
    profile.end_frame(3, 100);
    REQUIRE(profile.frames().size() == 2);
    CHECK(profile.frames()[0].sections[present].inclusive_ns == 40);
    CHECK(profile.frames()[1].sections[present].inclusive_ns == 20);
    CHECK(profile.frames()[1].sections[present].calls == 1);
}

TEST_CASE("a section inside itself counts its inclusive time once") {
    FrameProfile profile = recording_from(0);
    const auto outer = profile.open(present, 10);
    const auto inner = profile.open(present, 20);
    profile.close(inner, 30);
    profile.close(outer, 40);
    profile.end_frame(2, 50);
    CHECK(profile.frames()[0].sections[present].inclusive_ns == 30);
    CHECK(profile.frames()[0].sections[present].self_ns == 30);
    CHECK(profile.frames()[0].sections[present].calls == 2);
}

TEST_CASE("what a jump left open is closed with the section around it, and only once") {
    FrameProfile profile = recording_from(0);
    const auto outer = profile.open(present, 10);
    const auto abandoned = profile.open(sleep, 20);
    profile.close(outer, 40);
    profile.close(abandoned, 45);
    const auto left = profile.open(sleep, 50);
    profile.close_all(60);
    const auto later = profile.open(present, 70);
    profile.close(left, 75); // of before close_all: the section open now stays
    profile.close(later, 80);
    profile.end_frame(2, 100);
    CHECK(profile.frames()[0].sections[sleep].self_ns == 20 + 10);
    CHECK(profile.frames()[0].sections[present].self_ns == 10 + 10);
    CHECK(self_total(profile.frames()[0]) == 100);
}

TEST_CASE("a section opened before recording began closes nothing") {
    FrameProfile profile(sections, passes, 10);
    const auto early = profile.open(present, 0);
    profile.start(5);
    const auto opened = profile.open(sleep, 10);
    profile.close(early, 15);
    profile.end_frame(1, 20);
    profile.close(opened, 25);
    profile.end_frame(2, 40);
    CHECK(profile.frames()[0].sections[sleep].self_ns == 5);
}

TEST_CASE("time charged to another section is never more than there was") {
    FrameProfile profile = recording_from(0);
    const auto opened = profile.open(present, 10);
    profile.charge(swap, 15, 30);
    profile.charge(swap, 1000, 35);
    profile.close(opened, 40);
    profile.end_frame(2, 50);
    const ProfiledFrame &frame = profile.frames()[0];
    CHECK(frame.swap_ns == 25);
    CHECK(frame.sections[present].self_ns == 5);
    CHECK(frame.sections[present].inclusive_ns == 30);
    CHECK(self_total(frame) == 50);
}

TEST_CASE("the oldest frames go, and GPU times find theirs by number") {
    FrameProfile profile = recording_from(0, 3);
    for (std::uint64_t i = 2; i < 8; ++i)
        profile.end_frame(i * 10, i * 100);
    REQUIRE(profile.frames().size() == 3);
    CHECK(profile.frames().front().number == 50);
    const std::array<std::uint64_t, 2> gpu = {3, 4};
    profile.set_gpu_times(60, gpu);
    profile.set_gpu_times(20, gpu); // gone
    profile.set_gpu_times(65, gpu); // never was
    REQUIRE(profile.frame(60));
    CHECK(profile.frame(60)->gpu_total_ns() == 7);
    CHECK(profile.frame(50)->gpu_ns.empty());
    CHECK(profile.frame(65) == nullptr);
}

TEST_CASE("a summary, its spikes and the sections by share of the work") {
    FrameProfile profile = recording_from(0);
    std::uint64_t now = 0;
    for (std::uint64_t i = 0; i < 10; ++i) {
        const std::uint64_t work = i == 9 ? 30 * ms : 4 * ms;
        profile.set_base(player, now);
        now += work;
        const auto wait = profile.open(sleep, now);
        now += 12 * ms;
        profile.close(wait, now);
        profile.end_frame(i + 2, now);
    }
    const auto frames = frames_within(profile, 1000 * ms);
    REQUIRE(frames.size() == 10);
    const ProfileSummary summary = profile_summary(frames);
    CHECK(summary.work_median_ms == doctest::Approx(4));
    CHECK(summary.work_most_ms == doctest::Approx(30));
    CHECK(summary.wait_average_ms == doctest::Approx(12));
    CHECK(summary.per_second == doctest::Approx(1000 / 18.6));
    CHECK(spike_threshold_ms(summary, 0) == doctest::Approx(10));
    CHECK(spike_threshold_ms(summary, 7) == 7);
    const auto rows = section_summaries(profile, frames);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].section == sleep);
    CHECK(rows[0].work_share == 0);
    CHECK(rows[1].work_share == doctest::Approx(1));
    CHECK(rows[1].self_most_ms == doctest::Approx(30));
    CHECK(frames_within(profile, 40 * ms).size() == 1); // the last frame is 42 ms
    CHECK(profile_summary({}).frames == 0);
}

TEST_CASE("the CSV has main's columns and the frame's own rows") {
    FrameProfile profile = recording_from(0);
    profile.set_base(player, 0);
    profile.end_frame(7, 2 * ms);
    const std::array<std::uint64_t, 2> gpu = {ms, ms / 2};
    profile.set_gpu_times(7, gpu);
    CHECK(profile_csv(profile, 0, 100) == "7,0.000,player,Game,2.0000,2.0000,1\n"
                                          "7,0.000,frame.total,Frame,2.0000,2.0000,1\n"
                                          "7,0.000,gpu.world,Frame,1.0000,1.0000,1\n"
                                          "7,0.000,gpu.interface,Frame,0.5000,0.5000,1\n"
                                          "7,0.000,gpu.total,Frame,1.5000,1.5000,1\n");
    CHECK(profile_csv(profile, 8, 100).empty());
}
