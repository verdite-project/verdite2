#include "mdec.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

// The bitstream format and the MDEC's arithmetic follow the public descriptions
// of the PlayStation movie format: the MPEG-1 intra coefficient table with a
// 6-bit run and 10-bit level escape; a raw 10-bit DC in version 2; in version 3
// an MPEG-1 DC size code and difference, in steps of 4, per component.

namespace kf::psx::mdec {
namespace {
constexpr std::size_t frame_header_bytes = 8;
constexpr u16 frame_magic = 0x3800;
constexpr u16 version_raw_dc = 2;
constexpr u16 version_differential_dc = 3;
constexpr std::size_t blocks_per_macroblock = 6;
constexpr std::size_t block_coefficients = 64;
constexpr unsigned dc_bits = 10;
constexpr unsigned escape_run_bits = 6;
constexpr unsigned escape_level_bits = 10;
// A frame can hold no more codes than this (LIBPRESS's buffers are smaller).
constexpr std::size_t maximum_codes = 0x20000;

struct AcCode {
    const char *bits; // without the trailing sign bit
    u8 run;
    u8 level;
};
// MPEG-1 Table B.14, the coefficients after the first.
constexpr AcCode ac_codes[] = {
    {"11", 0, 1}, {"011", 1, 1}, {"0100", 0, 2}, {"0101", 2, 1}, {"00101", 0, 3}, {"00111", 3, 1},
    {"00110", 4, 1}, {"000110", 1, 2}, {"000111", 5, 1}, {"000101", 6, 1}, {"000100", 7, 1},
    {"0000110", 0, 4}, {"0000100", 2, 2}, {"0000111", 8, 1}, {"0000101", 9, 1},
    {"00100110", 0, 5}, {"00100001", 0, 6}, {"00100101", 1, 3}, {"00100100", 3, 2}, {"00100111", 10, 1},
    {"00100011", 11, 1}, {"00100010", 12, 1}, {"00100000", 13, 1},
    {"0000001010", 0, 7}, {"0000001100", 1, 4}, {"0000001011", 2, 3}, {"0000001111", 4, 2},
    {"0000001001", 5, 2}, {"0000001110", 14, 1}, {"0000001101", 15, 1}, {"0000001000", 16, 1},
    {"000000011101", 0, 8}, {"000000011000", 0, 9}, {"000000010011", 0, 10}, {"000000010000", 0, 11},
    {"000000011011", 1, 5}, {"000000010100", 2, 4}, {"000000011100", 3, 3}, {"000000010010", 4, 3},
    {"000000011110", 6, 2}, {"000000010101", 7, 2}, {"000000010001", 8, 2}, {"000000011111", 17, 1},
    {"000000011010", 18, 1}, {"000000011001", 19, 1}, {"000000010111", 20, 1}, {"000000010110", 21, 1},
    {"0000000011010", 0, 12}, {"0000000011001", 0, 13}, {"0000000011000", 0, 14}, {"0000000010111", 0, 15},
    {"0000000010110", 1, 6}, {"0000000010101", 1, 7}, {"0000000010100", 2, 5}, {"0000000010011", 3, 4},
    {"0000000010010", 5, 3}, {"0000000010001", 9, 2}, {"0000000010000", 10, 2}, {"0000000011111", 22, 1},
    {"0000000011110", 23, 1}, {"0000000011101", 24, 1}, {"0000000011100", 25, 1}, {"0000000011011", 26, 1},
    {"00000000011111", 0, 16}, {"00000000011110", 0, 17}, {"00000000011101", 0, 18},
    {"00000000011100", 0, 19}, {"00000000011011", 0, 20}, {"00000000011010", 0, 21},
    {"00000000011001", 0, 22}, {"00000000011000", 0, 23}, {"00000000010111", 0, 24},
    {"00000000010110", 0, 25}, {"00000000010101", 0, 26}, {"00000000010100", 0, 27},
    {"00000000010011", 0, 28}, {"00000000010010", 0, 29}, {"00000000010001", 0, 30},
    {"00000000010000", 0, 31},
    {"000000000011000", 0, 32}, {"000000000010111", 0, 33}, {"000000000010110", 0, 34},
    {"000000000010101", 0, 35}, {"000000000010100", 0, 36}, {"000000000010011", 0, 37},
    {"000000000010010", 0, 38}, {"000000000010001", 0, 39}, {"000000000010000", 0, 40},
    {"000000000011111", 1, 8}, {"000000000011110", 1, 9}, {"000000000011101", 1, 10},
    {"000000000011100", 1, 11}, {"000000000011011", 1, 12}, {"000000000011010", 1, 13},
    {"000000000011001", 1, 14},
    {"0000000000010011", 1, 15}, {"0000000000010010", 1, 16}, {"0000000000010001", 1, 17},
    {"0000000000010000", 1, 18}, {"0000000000010100", 6, 3}, {"0000000000011010", 11, 2},
    {"0000000000011001", 12, 2}, {"0000000000011000", 13, 2}, {"0000000000010111", 14, 2},
    {"0000000000010110", 15, 2}, {"0000000000010101", 16, 2}, {"0000000000011111", 27, 1},
    {"0000000000011110", 28, 1}, {"0000000000011101", 29, 1}, {"0000000000011100", 30, 1},
    {"0000000000011011", 31, 1},
};
constexpr const char *end_of_block_bits = "10";

// Version 3's DC size codes, MPEG-1 Tables B.12 and B.13, indexed by size.
constexpr std::array<const char *, 9> luma_dc_size_codes = {
    "100", "00", "01", "101", "110", "1110", "11110", "111110", "1111110"};
constexpr std::array<const char *, 9> chroma_dc_size_codes = {
    "00", "01", "10", "110", "1110", "11110", "111110", "1111110", "11111110"};
constexpr int dc_difference_step = 4;
// Version 3 ends a frame's data with ten 1 bits where a DC would be.
constexpr unsigned end_of_frame_code = 0x3ff;
constexpr const char *escape_bits = "000001";

// The MDEC's default quantization table (MPEG-1's intra matrix with a DC
// weight of 2), in natural order.
constexpr std::array<u8, block_coefficients> quant_table = {
    2,  16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37,
    19, 22, 26, 27, 29, 34, 34, 38, 22, 22, 26, 27, 29, 34, 37, 40,
    22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32, 35, 40, 48, 58,
    26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83,
};
constexpr std::array<u8, block_coefficients> zigzag = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6,  7,  14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
};

// What the next 16 bits of a block's AC data start with.
enum class CodeKind : u8 { Invalid, Coefficient, EndOfBlock, Escape };
struct CodeEntry {
    CodeKind kind;
    u8 length; // without the sign bit
    u8 run;
    u8 level;
};
constexpr unsigned lookup_bits = 16;

struct CodeLookup {
    std::array<CodeEntry, 1u << lookup_bits> entries{};

    void add(const char *bits, CodeEntry entry) {
        unsigned prefix = 0;
        unsigned length = 0;
        for (; bits[length]; ++length)
            prefix = prefix << 1 | (bits[length] == '1');
        entry.length = static_cast<u8>(length);
        const unsigned free_bits = lookup_bits - length;
        for (unsigned tail = 0; tail < (1u << free_bits); ++tail)
            entries[prefix << free_bits | tail] = entry;
    }

    CodeLookup() {
        for (const auto &code : ac_codes)
            add(code.bits, {CodeKind::Coefficient, 0, code.run, code.level});
        add(end_of_block_bits, {CodeKind::EndOfBlock, 0, 0, 0});
        add(escape_bits, {CodeKind::Escape, 0, 0, 0});
    }
};
const CodeLookup &code_lookup() {
    static const CodeLookup lookup;
    return lookup;
}

// Reads 16-bit little-endian words, most significant bit first.
class BitReader {
public:
    explicit BitReader(std::span<const u8> bytes) : bytes_(bytes) {}

    unsigned peek(unsigned count) const {
        unsigned value = 0;
        for (unsigned i = 0; i < count; ++i)
            value = value << 1 | bit_at(position_ + i);
        return value;
    }
    unsigned read(unsigned count) {
        const unsigned value = peek(count);
        position_ += count;
        return value;
    }
    bool exhausted() const { return position_ > bytes_.size() * 8; }

private:
    // Bits past the end read as zero; exhausted() reports the overrun.
    unsigned bit_at(std::size_t index) const {
        const std::size_t word = index / 16;
        if (word * 2 + 1 >= bytes_.size())
            return 0;
        const unsigned value = bytes_[word * 2] | bytes_[word * 2 + 1] << 8;
        return value >> (15 - index % 16) & 1;
    }

    std::span<const u8> bytes_;
    std::size_t position_ = 0;
};

u16 run_level(unsigned run, int level) {
    return static_cast<u16>(run << escape_level_bits | (static_cast<unsigned>(level) & 0x3ff));
}

// Appends one block's AC codes and its end; false on a code no table has.
bool decode_block_ac(BitReader &reader, std::vector<u16> &codes) {
    const auto &lookup = code_lookup();
    for (std::size_t coefficient = 1; coefficient < block_coefficients * 2; ++coefficient) {
        const CodeEntry entry = lookup.entries[reader.peek(lookup_bits)];
        switch (entry.kind) {
        case CodeKind::Invalid:
            return false;
        case CodeKind::EndOfBlock:
            reader.read(entry.length);
            codes.push_back(end_of_block);
            return true;
        case CodeKind::Escape: {
            reader.read(entry.length);
            const unsigned run = reader.read(escape_run_bits);
            codes.push_back(static_cast<u16>(run << escape_level_bits | reader.read(escape_level_bits)));
            break;
        }
        case CodeKind::Coefficient: {
            reader.read(entry.length);
            const bool negative = reader.read(1) != 0;
            codes.push_back(run_level(entry.run, negative ? -entry.level : entry.level));
            break;
        }
        }
        if (reader.exhausted())
            return false;
    }
    return false;
}

u16 le16(std::span<const u8> bytes, std::size_t offset) {
    return static_cast<u16>(bytes[offset] | bytes[offset + 1] << 8);
}

bool matches(const BitReader &reader, const char *code) {
    unsigned length = 0;
    unsigned value = 0;
    for (; code[length]; ++length)
        value = value << 1 | (code[length] == '1');
    return reader.peek(length) == value;
}

// Reads a version 3 DC difference; nullopt when no size code matches.
std::optional<int> read_dc_difference(BitReader &reader, const std::array<const char *, 9> &size_codes) {
    for (unsigned size = 0; size < size_codes.size(); ++size) {
        if (!matches(reader, size_codes[size]))
            continue;
        reader.read(static_cast<unsigned>(std::char_traits<char>::length(size_codes[size])));
        if (size == 0)
            return 0;
        const auto bits = static_cast<int>(reader.read(size));
        // MPEG-1: a leading 0 bit marks a negative difference.
        return (bits >> (size - 1)) ? bits : bits - ((1 << size) - 1);
    }
    return std::nullopt;
}

// Per-component DC predictors of a version 3 frame: Cr, Cb, luma.
struct DcPredictors {
    std::array<int, 3> previous{};
};

std::optional<unsigned> read_dc(BitReader &reader, u16 version, std::size_t block, DcPredictors &predictors) {
    if (version == version_raw_dc)
        return reader.read(dc_bits);
    const bool luma = block >= 2;
    const auto difference = read_dc_difference(reader, luma ? luma_dc_size_codes : chroma_dc_size_codes);
    if (!difference)
        return std::nullopt;
    int &previous = predictors.previous[luma ? 2 : block];
    previous += *difference * dc_difference_step;
    if (previous < -512 || previous > 511)
        return std::nullopt;
    return static_cast<unsigned>(previous) & 0x3ff;
}

// A coefficient block in natural order, dequantized as the MDEC does.
using Block = std::array<float, block_coefficients>;

int sign_extend_10(unsigned value) {
    return (value & 0x200) ? static_cast<int>(value) - 0x400 : static_cast<int>(value);
}

void inverse_dct(Block &block) {
    static const auto basis = [] {
        std::array<float, 64> table{};
        for (std::size_t x = 0; x < 8; ++x)
            for (std::size_t u = 0; u < 8; ++u) {
                const float scale = u == 0 ? std::sqrt(0.125f) : 0.5f;
                table[x * 8 + u] = scale * std::cos(static_cast<float>((2 * x + 1) * u) * 3.14159265f / 16);
            }
        return table;
    }();
    Block rows{};
    for (std::size_t y = 0; y < 8; ++y)
        for (std::size_t x = 0; x < 8; ++x) {
            float sum = 0;
            for (std::size_t u = 0; u < 8; ++u)
                sum += basis[x * 8 + u] * block[y * 8 + u];
            rows[y * 8 + x] = sum;
        }
    for (std::size_t x = 0; x < 8; ++x)
        for (std::size_t y = 0; y < 8; ++y) {
            float sum = 0;
            for (std::size_t v = 0; v < 8; ++v)
                sum += basis[y * 8 + v] * rows[v * 8 + x];
            block[y * 8 + x] = sum;
        }
}

u8 clamp_channel(float value) {
    return static_cast<u8>(std::clamp(std::lround(value), 0l, 255l));
}
}

std::vector<u16> decode_bitstream(std::span<const u8> frame) {
    if (frame.size() < frame_header_bytes || le16(frame, 2) != frame_magic)
        return {};
    const u16 version = le16(frame, 6);
    if (version != version_raw_dc && version != version_differential_dc)
        return {};
    const unsigned quantizer = le16(frame, 4) & 0x3f;
    // The header counts the codes in 32-bit pairs; it bounds the output.
    const std::size_t declared_codes = std::size_t(le16(frame, 0)) * 2;
    if (declared_codes == 0 || declared_codes > maximum_codes)
        return {};
    std::vector<u16> codes;
    codes.reserve(declared_codes);
    BitReader reader(frame.subspan(frame_header_bytes));
    std::size_t blocks = 0;
    std::size_t complete = 0;
    DcPredictors predictors;
    while (codes.size() < declared_codes) {
        if (version == version_differential_dc && reader.peek(dc_bits) == end_of_frame_code)
            break;
        const auto dc = read_dc(reader, version, blocks % blocks_per_macroblock, predictors);
        if (!dc || reader.exhausted())
            break;
        codes.push_back(static_cast<u16>(quantizer << escape_level_bits | *dc));
        if (!decode_block_ac(reader, codes))
            break;
        if (++blocks % blocks_per_macroblock == 0)
            complete = codes.size();
    }
    // Keep whole macroblocks only: a damaged tail must not shift the picture.
    codes.resize(complete);
    return codes;
}

MacroblockReader::MacroblockReader(std::span<const u16> codes) : codes_(codes) {}

bool MacroblockReader::next_bgr15(std::span<u16, macroblock_pixels> pixels) {
    std::array<Block, blocks_per_macroblock> blocks{};
    std::size_t position = position_;
    for (auto &block : blocks) {
        // Padding codes may sit between blocks.
        while (position < codes_.size() && codes_[position] == end_of_block)
            ++position;
        if (position >= codes_.size())
            return false;
        const unsigned quantizer = codes_[position] >> escape_level_bits;
        block[0] = static_cast<float>(sign_extend_10(codes_[position] & 0x3ff) * quant_table[0]);
        ++position;
        std::size_t index = 0;
        while (position < codes_.size() && codes_[position] != end_of_block) {
            index += (codes_[position] >> escape_level_bits) + 1;
            if (index >= block_coefficients)
                break;
            const int level = sign_extend_10(codes_[position] & 0x3ff);
            const std::size_t natural = zigzag[index];
            block[natural] = static_cast<float>(level * static_cast<int>(quant_table[natural] * quantizer)) / 8.0f;
            ++position;
        }
        // Skip to this block's end, so a malformed block cannot swallow the next.
        while (position < codes_.size() && codes_[position] != end_of_block)
            ++position;
        if (position < codes_.size())
            ++position;
        inverse_dct(block);
    }
    position_ = position;

    const Block &cr = blocks[0];
    const Block &cb = blocks[1];
    for (std::size_t y = 0; y < macroblock_side_px; ++y)
        for (std::size_t x = 0; x < macroblock_side_px; ++x) {
            const Block &luma = blocks[2 + (y / 8) * 2 + x / 8];
            const float luminance = luma[(y % 8) * 8 + x % 8] + 128.0f;
            const std::size_t chroma = (y / 2) * 8 + x / 2;
            const u8 r = clamp_channel(luminance + 1.402f * cr[chroma]);
            const u8 g = clamp_channel(luminance - 0.3437f * cb[chroma] - 0.7143f * cr[chroma]);
            const u8 b = clamp_channel(luminance + 1.772f * cb[chroma]);
            pixels[y * macroblock_side_px + x] = static_cast<u16>(r >> 3 | (g >> 3) << 5 | (b >> 3) << 10);
        }
    return true;
}
}
