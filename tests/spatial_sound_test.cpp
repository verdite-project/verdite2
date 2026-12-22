// Unit tests for positional sound: the aim (kf/audio/spatial_aim.h) and one
// voice's rendering (kf/audio/spatial_voice.h).
#include <kf/audio/spatial_aim.h>
#include <kf/audio/spatial_voice.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

using namespace kf;

namespace {
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}
bool near(float a, float b, float within = 0.01f) { return std::abs(a - b) <= within; }

constexpr int fade = 0x6000;
constexpr int quarter_turn = 1024;
SoundSource source_at(int x, int z) { return {{x, 0, z}, 100, fade}; }

void directions_follow_the_turn() {
    const SoundSource north = source_at(0, 4096);
    expect(near(sound_direction(north, {}).ahead, 1), "yaw 0 faces +z");
    expect(near(sound_direction(source_at(-4096, 0), {}).left, 1), "-x is the left");
    expect(near(sound_direction(source_at(0, -4096), {}).ahead, -1), "-z is behind");
    // Bearings are measured as the game's yaw is: turned a quarter, the north is to one side.
    expect(near(sound_direction(north, {{}, quarter_turn}).left, -1), "a quarter turn puts it on the right");
    expect(near(sound_direction(north, {{}, -quarter_turn}).left, 1), "and the other way on the left");
    expect(near(sound_direction(north, {{}, 4 * quarter_turn}).ahead, 1), "a whole turn changes nothing");
    expect(near(sound_direction({{0, -4096, 0}, 100, fade}, {}).up, 1), "above is up");
    expect(near(sound_direction(source_at(0, 0), {}).ahead, 1), "on the listener: straight ahead");
    expect(near(sound_direction(source_at(-512, 0), {}).left, 0.5f), "closer than half a cell it eases to ahead");
}

float total(const SpatialTarget &target) { return target.left.level + target.right.level; }

void levels_follow_the_games_law() {
    for (const PositionalMode mode : {PositionalMode::speakers, PositionalMode::headphones}) {
        const SpatialTarget half = spatial_target(mode, source_at(0, fade / 2), {});
        // The game: half the volume, times sin 45 degrees over 0.83, in each ear.
        expect(near(half.left.level, 50 * 0.852f, 0.1f) && near(half.left.level, half.right.level),
               "half way to the fade distance, centred");
        expect(near(total(spatial_target(mode, source_at(0, fade), {})), 0), "nothing at the fade distance");
        expect(near(total(spatial_target(mode, source_at(0, 2 * fade), {})), 0), "or past it");
        SoundSource layered = source_at(0, fade / 2);
        layered.on_other_layer = true;
        expect(near(total(spatial_target(mode, layered, {})), total(half) / 2), "half on the other layer");
    }
    expect(near(total(spatial_target(PositionalMode::headphones, {{0, 0, 4096}, 100, 0}, {})), 0),
           "no fade distance: silent, not a division by zero");
}

void headphones_shade_the_far_ear() {
    const SpatialTarget left = spatial_target(PositionalMode::headphones, source_at(-4096, 0), {});
    expect(near(20 * std::log10(left.left.level / left.right.level), 4.8f, 0.1f), "4.8 dB between the ears");
    expect(near(left.left.delay_frames, 0) && near(left.right.delay_frames, 28.9f, 0.1f), "0.66 ms later in the far ear");
    expect(left.left.shelf > 1.9f && left.right.shelf < 0.5f, "bright near, dull far");
    const SpatialTarget right = spatial_target(PositionalMode::headphones, source_at(4096, 0), {});
    expect(near(right.right.level, left.left.level) && near(right.left.delay_frames, left.right.delay_frames),
           "the right mirrors the left");
}

void behind_is_told_from_front() {
    for (const PositionalMode mode : {PositionalMode::speakers, PositionalMode::headphones}) {
        const SpatialTarget front = spatial_target(mode, source_at(0, 4096), {});
        const SpatialTarget behind = spatial_target(mode, source_at(0, -4096), {});
        expect(front.rear == 0 && near(behind.rear, 0.5f), "only behind is dulled");
        expect(near(behind.left.level, behind.right.level), "straight behind is centred");
    }
}

// The voice's loudness in each ear for a tone, once it has settled.
StereoFrame loudness(const SpatialTarget &target, double hz) {
    SpatialVoice voice(target);
    StereoFrame peak;
    for (int i = 0; i < 8820; ++i) {
        const auto tone = static_cast<float>(std::sin(2 * std::numbers::pi * hz * i / mixer_rate_hz));
        const StereoFrame out = voice.process(tone);
        if (i < 4410)
            continue;
        peak = {std::max(peak.left, std::abs(out.left)), std::max(peak.right, std::abs(out.right))};
    }
    return peak;
}

void voices_play_their_target() {
    const StereoFrame plain = loudness({{.level = 80}, {.level = 20}}, 500);
    expect(near(plain.left, 80, 0.5f) && near(plain.right, 20, 0.5f), "levels alone pass a tone unchanged");
    const SpatialTarget shaded{{.level = 1, .shelf = 2}, {.level = 1, .shelf = 0.1f}};
    const StereoFrame low = loudness(shaded, 50), high = loudness(shaded, 15000);
    expect(near(low.left, 1, 0.02f) && near(low.right, 1, 0.02f), "a head shades no bass");
    expect(high.left > 1.9f && high.right < 0.2f, "but the treble by the shelf");
    const SpatialTarget behind{{.level = 1}, {.level = 1}, 0.5f};
    expect(loudness(behind, 100).left > 0.98f && loudness(behind, 12000).left < 0.62f, "behind loses treble");
}

void delays_are_in_frames() {
    SpatialVoice voice({{.level = 1, .delay_frames = 0}, {.level = 1, .delay_frames = 20}});
    int left_at = -1, right_at = -1;
    for (int i = 0; i < 64; ++i) {
        const StereoFrame out = voice.process(i == 0 ? 1.0f : 0.0f);
        if (out.left > 0.5f)
            left_at = i;
        if (out.right > 0.5f)
            right_at = i;
    }
    expect(left_at == 1 && right_at == 21, "an impulse: a frame of latency, then 20 more in the far ear");
}

void aiming_glides() {
    SpatialVoice voice({{.level = 0}, {.level = 100}});
    voice.aim({{.level = 100}, {.level = 0}});
    float last = 0, largest_step = 0;
    for (int i = 0; i < 4410; ++i) {
        const float now = voice.process(1).left;
        largest_step = std::max(largest_step, std::abs(now - last));
        last = now;
    }
    expect(largest_step < 0.5f, "a new aim is no click");
    expect(last > 99, "and is reached within 100 ms");
}
} // namespace

int main() {
    directions_follow_the_turn();
    levels_follow_the_games_law();
    headphones_shade_the_far_ear();
    behind_is_told_from_front();
    voices_play_their_target();
    delays_are_in_frames();
    aiming_glides();
    if (failures == 0)
        std::printf("spatial_sound: all passed\n");
    return failures == 0 ? 0 : 1;
}
