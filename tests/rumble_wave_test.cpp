// Unit tests for the finer pads' rumble (port/include/kf/platform/rumble_wave.h).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <kf/platform/rumble_wave.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

using namespace kf;

TEST_CASE("a Switch pad is stilled by the neutral report, its count in four bits") {
    CHECK(switch_rumble_report(std::nullopt, 0x13) ==
          SwitchRumbleReport{0x10, 0x03, 0x00, 0x01, 0x40, 0x40, 0x00, 0x01, 0x40, 0x40});
}

TEST_CASE("the strongest wave is the table's top, and both actuators play it") {
    const SwitchRumbleReport report = switch_rumble_report(RumbleWave{160, 1, 320, 1}, 0);
    CHECK(report[3] == (0xC8 | 0x01));
    CHECK(report[5] == 0x40 + 50);
    CHECK(std::equal(report.begin() + 2, report.begin() + 6, report.begin() + 6));
}

TEST_CASE("pitches and strengths out of reach are held to the pad's") {
    CHECK(switch_rumble_report(RumbleWave{1, 9, 1, 9}, 0) == switch_rumble_report(RumbleWave{40.875f, 1, 81.75f, 1}, 0));
    CHECK(switch_rumble_report(RumbleWave{9000, -1, 9000, -1}, 0) ==
          switch_rumble_report(RumbleWave{626, 0, 1252, 0}, 0));
    const float nan = std::numeric_limits<float>::quiet_NaN();
    CHECK(switch_rumble_report(RumbleWave{160, nan, 320, nan}, 0) == switch_rumble_report(std::nullopt, 0));
}

TEST_CASE("the DualSense's wave is on its actuators alone, without a jump, and fades to nothing") {
    HapticSound sound;
    std::vector<float> block(std::size_t{HapticSound::channels} * 480);
    sound.set(RumbleWave{100, 1, 400, 1});
    float last = 0, peak = 0, jump = 0;
    const auto play = [&] {
        sound.fill(block);
        peak = 0;
        for (std::size_t at = 0; at < block.size(); at += HapticSound::channels) {
            CHECK(block[at] == 0);
            CHECK(block[at + 1] == 0);
            CHECK(block[at + 2] == block[at + 3]);
            jump = std::max(jump, std::abs(block[at + 2] - last));
            last = block[at + 2];
            peak = std::max(peak, std::abs(last));
        }
    };
    play();
    play();
    CHECK(peak > 0.7f);
    CHECK(peak <= 1);
    sound.set(std::nullopt);
    play();
    play();
    CHECK(peak == 0);
    CHECK(jump < 0.05f);
}
