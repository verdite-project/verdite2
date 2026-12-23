#ifndef KF_TEXT_PROGRAM_READER_H
#define KF_TEXT_PROGRAM_READER_H

// Reads what a PlayStation program's code would build, without running the
// game: a walk over its MIPS that keeps only constants. The Japanese menus make
// their labels from numbers in the code, so this is how their words and places
// are read from the player's own disc.
//
// A value is known or not. One loaded from the game's memory is not; a branch on
// it falls through, and what depends on it is left out by the caller. A call is
// stepped over and forgets the registers a call may change.

#include <kf/platform/types.h>

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <vector>

namespace kf::text {
enum class Register : u8 { zero = 0, v0 = 2, a0 = 4, a1 = 5, a2 = 6, a3 = 7, sp = 29 };

// The program's file, header included. Addresses outside it have no value.
class ProgramImage {
public:
    explicit ProgramImage(std::vector<u8> file);
    [[nodiscard]] std::optional<u8> byte_at(u32 address) const;
    [[nodiscard]] std::optional<u32> word_at(u32 address) const;

private:
    std::vector<u8> file_;
    u32 base_ = 0; // the address of the file's first byte
};

// The registers and the bytes written, as a walk left them.
class ProgramState {
public:
    explicit ProgramState(const ProgramImage &image) : image_(&image) {}
    [[nodiscard]] std::optional<u32> get(Register name) const { return get(static_cast<int>(name)); }
    [[nodiscard]] std::optional<u32> get(int number) const;
    void set(int number, std::optional<u32> value);
    [[nodiscard]] std::optional<u8> byte_at(u32 address) const;
    [[nodiscard]] std::optional<u16> half_at(u32 address) const;
    [[nodiscard]] std::optional<u32> word_at(u32 address) const;
    // An instruction that is not a jump or a branch.
    void execute(u32 instruction);

private:
    void execute_on_registers(u32 instruction);
    void execute_on_memory(u32 instruction, u32 address);
    void write(u32 address, std::optional<u32> value, int bytes);
    void load_part(int target, u32 word_address, int first_byte, int bytes, int shift);

    const ProgramImage *image_;
    std::array<std::optional<u32>, 32> registers_{};
    std::map<u32, u8> written_;
};

// How a walk takes branches: as the program would, or straight down past every
// one, which reads a page whose labels are all built in line.
enum class WalkPath { followed, straight };
struct ProgramCall {
    u32 at = 0;     // the call instruction's address
    u32 target = 0; // 0 when it is in a register
};
struct SeededRegister {
    Register name;
    u32 value;
};
struct WalkStart {
    u32 entry = 0;
    WalkPath path = WalkPath::straight;
    std::vector<SeededRegister> seeds = {};
};
// The state at the first call that stops the walk, its delay slot done. Nothing
// when none does.
[[nodiscard]] std::optional<ProgramState> walk_to_call(const ProgramImage &image, const WalkStart &start,
                                                       const std::function<bool(const ProgramCall &)> &stops);
// The state when the routine returns.
[[nodiscard]] std::optional<ProgramState> walk_to_return(const ProgramImage &image, const WalkStart &start);
// The routine an address is in, by the stack frame it opens with.
[[nodiscard]] std::optional<u32> routine_of(const ProgramImage &image, u32 address);
} // namespace kf::text

#endif // KF_TEXT_PROGRAM_READER_H
