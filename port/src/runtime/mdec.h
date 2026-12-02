#ifndef KF_RUNTIME_MDEC_H
#define KF_RUNTIME_MDEC_H

// The movie decoder: what LIBPRESS's DecDCTvlc does in software and the MDEC
// chip does in hardware, for the PlayStation's STR movie frames.

#include <kf/platform/types.h>

#include <cstddef>
#include <span>
#include <vector>

namespace kf::psx::mdec {
inline constexpr std::size_t macroblock_side_px = 16;
inline constexpr std::size_t macroblock_pixels = macroblock_side_px * macroblock_side_px;
// Ends each block in the run-level codes.
inline constexpr u16 end_of_block = 0xfe00;

// Decodes one movie frame's bitstream (the "BS" format, version 2 or 3) into the
// run-level codes the MDEC reads: per block a DC code (quantizer << 10 | DC),
// then (run << 10 | level) codes, then end_of_block. Blocks come six to a
// macroblock (Cr, Cb, then the four luma blocks). Returns no codes when the
// frame is malformed, truncated, or another version.
std::vector<u16> decode_bitstream(std::span<const u8> frame);

// Turns run-level codes into pixels a macroblock at a time, as the MDEC does.
// Borrows the codes; they must outlive the reader.
class MacroblockReader {
public:
    explicit MacroblockReader(std::span<const u16> codes);

    // Decodes the next 16x16 macroblock as 15-bit BGR pixels, row major.
    // Returns false, leaving the pixels alone, when the codes run out.
    bool next_bgr15(std::span<u16, macroblock_pixels> pixels);

private:
    std::span<const u16> codes_;
    std::size_t position_ = 0;
};
}

#endif // KF_RUNTIME_MDEC_H
