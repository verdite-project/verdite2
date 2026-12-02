#include "mdec.h"
#include "runtime.h"

#include <kf/psx/sdk.h>

#include <array>
#include <algorithm>
#include <optional>

// LIBPRESS's movie decoder calls on the software MDEC (mdec.h). DecDCTvlc
// writes run-level codes as LIBPRESS does: a header word holding the code
// count in 32-bit words, then the codes two to a word. The decoder's output
// is synchronous: each DecDCTout fills its buffer and runs the callback,
// which may queue the next slice.

namespace kf::psx {
namespace {
constexpr u_long mdec_decode_command = 0x38000000;
constexpr u_long header_word_count_mask = 0xffff;
// The smallest code buffer a caller passes (OPEN's and END's vlcbuf0/1).
constexpr std::size_t code_buffer_words = 320 / 2 * 256;
constexpr std::size_t macroblock_words = mdec::macroblock_pixels / 2;

struct Decoder {
    void (*output_callback)();
    bool in_callback;
    bool pending;
    u_long *output;
    std::size_t output_words;
    std::span<const u16> codes;
    std::optional<mdec::MacroblockReader> reader;
};
Decoder decoder;

void fill_output() {
    auto *pixels = reinterpret_cast<u16 *>(decoder.output);
    const std::size_t macroblocks = decoder.output_words / macroblock_words;
    for (std::size_t i = 0; i < macroblocks; ++i) {
        std::span<u16, mdec::macroblock_pixels> target(pixels + i * mdec::macroblock_pixels,
                                                         mdec::macroblock_pixels);
        if (!decoder.reader || !decoder.reader->next_bgr15(target))
            std::fill(target.begin(), target.end(), u16{0});
    }
}
}
}

using namespace kf;
using namespace kf::psx;

extern "C" {
void DecDCTReset(int) { decoder = {}; }

void DecDCTvlc(u_long *bs, u_long *buf) {
    const auto codes = mdec::decode_bitstream(cd_stream_frame(bs));
    if (codes.empty())
        warn_once("a movie frame the decoder could not read");
    const std::size_t words = std::min((codes.size() + 1) / 2, code_buffer_words - 1);
    buf[0] = mdec_decode_command | static_cast<u_long>(words);
    auto *halves = reinterpret_cast<u16 *>(buf + 1);
    const std::size_t count = std::min(codes.size(), words * 2);
    std::copy_n(codes.begin(), count, halves);
    if (count < words * 2)
        halves[count] = mdec::end_of_block;
}

void DecDCTin(u_long *buf, int) {
    const std::size_t words = buf[0] & header_word_count_mask;
    decoder.codes = {reinterpret_cast<const u16 *>(buf + 1), words * 2};
    decoder.reader.emplace(decoder.codes);
}

void DecDCTout(u_long *buf, int size) {
    decoder.output = buf;
    decoder.output_words = size > 0 ? static_cast<std::size_t>(size) : 0;
    decoder.pending = true;
    if (decoder.in_callback)
        return;
    // The callback queues the next slice; run until it stops requesting more.
    while (decoder.pending) {
        decoder.pending = false;
        fill_output();
        if (!decoder.output_callback)
            break;
        decoder.in_callback = true;
        decoder.output_callback();
        decoder.in_callback = false;
    }
}

int DecDCToutCallback(void (*func)()) {
    decoder.output_callback = func;
    return 0;
}
}
