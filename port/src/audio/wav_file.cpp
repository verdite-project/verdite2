#include <kf/audio/wav_file.h>

#include <kf/platform/types.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace kf {
namespace {
constexpr std::size_t header_bytes = 44;
constexpr std::size_t frame_bytes = 4;
constexpr std::size_t frames_per_write = 256;

void put_u16(std::span<u8, 2> bytes, u32 word) {
    bytes[0] = static_cast<u8>(word);
    bytes[1] = static_cast<u8>(word >> 8);
}

void put_u32(std::span<u8, 4> bytes, u32 word) {
    put_u16(bytes.first<2>(), word);
    put_u16(bytes.last<2>(), word >> 16);
}

u32 pcm16(float sample) {
    const float scaled = std::clamp(sample, -1.0f, 1.0f) * 32767.0f;
    return static_cast<u32>(std::lrint(scaled));
}

void write_bytes(std::ofstream &file, std::span<const u8> bytes) {
    file.write(reinterpret_cast<const char *>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
} // namespace

WavFile::WavFile(const std::string &path) : file_(path, std::ios::binary | std::ios::trunc) { write_header(); }

WavFile::~WavFile() { write_header(); }

void WavFile::write_header() {
    constexpr std::size_t most_frames = (std::numeric_limits<u32>::max() - header_bytes) / frame_bytes;
    const u32 data_bytes = static_cast<u32>(std::min(frames_, most_frames) * frame_bytes);
    std::array<u8, header_bytes> header = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ',
                                           16, 0, 0, 0, 1, 0, 2, 0};
    const std::span<u8, header_bytes> bytes(header);
    put_u32(bytes.subspan<4, 4>(), data_bytes + header_bytes - 8);
    put_u32(bytes.subspan<24, 4>(), mixer_rate_hz);
    put_u32(bytes.subspan<28, 4>(), mixer_rate_hz * frame_bytes);
    put_u16(bytes.subspan<32, 2>(), frame_bytes);
    put_u16(bytes.subspan<34, 2>(), 16);
    std::ranges::copy(std::array<u8, 4>{'d', 'a', 't', 'a'}, header.begin() + 36);
    put_u32(bytes.subspan<40, 4>(), data_bytes);
    file_.seekp(0);
    write_bytes(file_, header);
    file_.seekp(0, std::ios::end);
    frames_in_header_ = frames_;
}

void WavFile::write(std::span<const StereoFrame> frames) {
    std::array<u8, frames_per_write * frame_bytes> bytes;
    while (!frames.empty()) {
        const auto batch = frames.first(std::min(frames.size(), frames_per_write));
        for (std::size_t i = 0; i < batch.size(); ++i) {
            const std::span<u8, frame_bytes> frame(bytes.data() + i * frame_bytes, frame_bytes);
            put_u16(frame.first<2>(), pcm16(batch[i].left));
            put_u16(frame.last<2>(), pcm16(batch[i].right));
        }
        write_bytes(file_, std::span<const u8>(bytes).first(batch.size() * frame_bytes));
        frames_ += batch.size();
        frames = frames.subspan(batch.size());
    }
    if (frames_ - frames_in_header_ >= mixer_rate_hz) {
        write_header();
        file_.flush();
    }
}
} // namespace kf
