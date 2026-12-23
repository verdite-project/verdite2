// Unit tests for the sound banks' samples (port/include/kf/audio/codec.h).
#include <kf/audio/codec.h>

#include <array>
#include <cstdio>
#include <vector>

using namespace kf;

namespace {
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

// Blocks of silence with these first two bytes: filter and shift, flags.
std::vector<u8> sample(const std::vector<std::array<u8, 2>> &headers) {
    std::vector<u8> out;
    for (const auto &header : headers) {
        out.insert(out.end(), header.begin(), header.end());
        out.insert(out.end(), KF_AUDIO_ADPCM_BLOCK_BYTES - header.size(), u8{0});
    }
    return out;
}

void a_loop_is_found() {
    KfAudioSampleInfo info{};
    expect(kf_audio_sample_info(sample({{0, 0}, {0, 4}, {0, 3}}), info) == KF_CODEC_OK, "read");
    expect(info.frames == 84 && info.loop_begin == 28 && info.loop_end == 84, "from the mark to the end");
}

// The disc's bank 41, sample 5: a load that failed here froze the game.
void leftover_bytes_play_as_on_the_console() {
    const std::vector<u8> data = sample({{237, 254}, {87, 69}, {83, 52}, {1, 16}, {204, 203}, {222, 220}, {0, 0}});
    KfAudioSampleInfo info{};
    expect(kf_audio_sample_info(data, info) == KF_CODEC_OK, "unknown flags and filters are not refused");
    expect(info.frames == 56 && info.loop_end == 0, "the second block ends it, with no loop");
    KfAudioPredictor predictor{};
    std::array<s16, KF_AUDIO_ADPCM_BLOCK_FRAMES> pcm{};
    expect(kf_audio_decode_block(std::span(data).first(KF_AUDIO_ADPCM_BLOCK_BYTES), predictor, pcm) == KF_CODEC_OK,
           "and its blocks decode");
}
} // namespace

int main() {
    a_loop_is_found();
    leftover_bytes_play_as_on_the_console();
    if (failures == 0)
        std::printf("codec: all passed\n");
    return failures == 0 ? 0 : 1;
}
