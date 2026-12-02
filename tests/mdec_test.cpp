// Unit tests for the software movie decoder (port/src/runtime/mdec.h).
#include "mdec.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <string_view>
#include <vector>

using namespace kf;
using namespace kf::psx;

namespace {
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}

// Writes bits most significant first into 16-bit little-endian words.
class BitWriter {
public:
    void put(unsigned value, unsigned count) {
        for (unsigned i = count; i-- > 0;)
            bits_.push_back((value >> i & 1) != 0);
    }
    void put(std::string_view pattern) {
        for (char c : pattern)
            bits_.push_back(c == '1');
    }
    std::vector<u8> frame(u16 code_pairs, u16 quantizer, u16 version) const {
        std::vector<u8> bytes = {u8(code_pairs), u8(code_pairs >> 8), 0x00, 0x38,
                                 u8(quantizer), u8(quantizer >> 8), u8(version), u8(version >> 8)};
        for (std::size_t word = 0; word * 16 < bits_.size(); ++word) {
            unsigned value = 0;
            for (std::size_t bit = 0; bit < 16; ++bit) {
                const std::size_t index = word * 16 + bit;
                value = value << 1 | (index < bits_.size() && bits_[index]);
            }
            bytes.push_back(u8(value));
            bytes.push_back(u8(value >> 8));
        }
        return bytes;
    }

private:
    std::vector<bool> bits_;
};

// One macroblock whose blocks hold only a DC value; luma_dc goes to the four luma blocks.
BitWriter flat_macroblock(unsigned luma_dc) {
    BitWriter writer;
    for (int block = 0; block < 6; ++block) {
        writer.put(block < 2 ? 0 : luma_dc, 10);
        writer.put("10");
    }
    return writer;
}

void decodes_dc_and_end_of_block() {
    const auto codes = mdec::decode_bitstream(flat_macroblock(0).frame(6, 1, 2));
    expect(codes.size() == 12, "a flat macroblock is six DC codes and six ends");
    expect(codes.size() == 12 && codes[0] == (1 << 10) && codes[1] == mdec::end_of_block,
           "the DC code carries the quantizer");
}

void decodes_ac_codes_and_escape() {
    BitWriter writer;
    writer.put(0, 10);
    writer.put("110");    // run 0, +1
    writer.put("111");    // run 0, -1
    writer.put("0101" "0"); // run 2, +1
    writer.put("000001"); // escape: run 5, level -16
    writer.put(5, 6);
    writer.put(0x3f0, 10);
    writer.put("10");
    for (int block = 1; block < 6; ++block) {
        writer.put(0, 10);
        writer.put("10");
    }
    const auto codes = mdec::decode_bitstream(writer.frame(8, 1, 2));
    const std::vector<u16> first = {1 << 10, 0x0001, 0x03ff, (2 << 10) | 1, (5 << 10) | 0x3f0, mdec::end_of_block};
    expect(codes.size() == 16 && std::equal(first.begin(), first.end(), codes.begin()),
           "AC codes, signs and the escape decode to run-level codes");
}

void refuses_other_versions_and_damage() {
    expect(mdec::decode_bitstream(flat_macroblock(0).frame(6, 1, 1)).empty(), "version 1 is refused");
    expect(mdec::decode_bitstream({}).empty(), "an empty frame is refused");
    BitWriter damaged;
    damaged.put(0, 10);
    damaged.put("0000000000000000"); // no code starts with sixteen zeros
    expect(mdec::decode_bitstream(damaged.frame(6, 1, 2)).empty(), "an unknown code leaves no partial macroblock");
}

void decodes_version_3_differences() {
    // Cr: size 1 "01", bit 1 -> +1 (x4 = 4); Cb: size 0 "00"; luma: size 2 "01", bits 00 -> -3 (x4 = -12),
    // then three more luma blocks with no difference: they keep -12.
    BitWriter writer;
    writer.put("01" "1" "10");
    writer.put("00" "10");
    writer.put("01" "00" "10");
    for (int block = 3; block < 6; ++block)
        writer.put("100" "10");
    const auto codes = mdec::decode_bitstream(writer.frame(6, 1, 3));
    expect(codes.size() == 12, "a version 3 macroblock decodes");
    expect(codes.size() == 12 && codes[0] == ((1 << 10) | 4) && codes[2] == (1 << 10) &&
               codes[4] == ((1 << 10) | (0x400 - 12)) && codes[10] == ((1 << 10) | (0x400 - 12)),
           "DC differences accumulate per component in steps of 4");
}

u16 gray_bgr15(unsigned level) { return u16(level >> 3 | (level >> 3) << 5 | (level >> 3) << 10); }

void decodes_flat_macroblocks_to_gray() {
    const auto zero = mdec::decode_bitstream(flat_macroblock(0).frame(6, 1, 2));
    const auto bright = mdec::decode_bitstream(flat_macroblock(64).frame(6, 1, 2));
    std::array<u16, mdec::macroblock_pixels> pixels{};
    mdec::MacroblockReader zero_reader(zero);
    expect(zero_reader.next_bgr15(pixels) && pixels[0] == gray_bgr15(128) && pixels[255] == gray_bgr15(128),
           "DC 0 is mid gray");
    expect(!zero_reader.next_bgr15(pixels), "the reader stops at the end of the codes");
    mdec::MacroblockReader bright_reader(bright);
    // DC 64 times the DC weight 2 is 128; the inverse DCT divides a flat block by 8.
    expect(bright_reader.next_bgr15(pixels) && pixels[17] == gray_bgr15(144), "luma DC raises every pixel");
}
}

int main() {
    decodes_dc_and_end_of_block();
    decodes_ac_codes_and_escape();
    refuses_other_versions_and_damage();
    decodes_flat_macroblocks_to_gray();
    decodes_version_3_differences();
    if (failures == 0)
        std::printf("mdec_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
