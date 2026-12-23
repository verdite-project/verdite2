#include <kf/text/program_reader.h>

#include <algorithm>

namespace kf::text {
namespace {
constexpr std::size_t header_bytes = 0x800, text_address_at = 0x18;
constexpr u32 stack_address = 0x7F000000; // outside any program
constexpr int most_steps = 100'000;

struct Fields {
    explicit Fields(u32 word)
        : op(word >> 26), rs(static_cast<int>((word >> 21) & 31)), rt(static_cast<int>((word >> 16) & 31)),
          rd(static_cast<int>((word >> 11) & 31)), shift((word >> 6) & 31), function(word & 63),
          immediate(word & 0xFFFF), extended(static_cast<u32>(static_cast<s32>(static_cast<s16>(word & 0xFFFF)))) {}
    u32 op;
    int rs, rt, rd;
    u32 shift, function, immediate, extended;
};

enum class Flow { none, jump, call, leave };
struct Step {
    Flow flow = Flow::none;
    u32 target = 0; // where a jump or taken branch goes, or the call's
};

bool is_branch_taken(const Fields &f, const ProgramState &state) {
    const auto left = state.get(f.rs), right = state.get(f.rt);
    if (!left)
        return false;
    if (f.op == 4 || f.op == 5)
        return right && (*left == *right) == (f.op == 4);
    const auto value = static_cast<s32>(*left);
    switch (f.op) {
    case 1: return (f.rt & 1) == 0 ? value < 0 : value >= 0;
    case 6: return value <= 0;
    default: return value > 0;
    }
}

Step step_at(u32 word, u32 pc, const ProgramState &state) {
    const Fields f(word);
    const u32 far_target = (pc & 0xF0000000) | ((word & 0x03FFFFFF) << 2);
    if (f.op == 0 && f.function == 8)
        return {Flow::leave, 0};
    if (f.op == 0 && f.function == 9)
        return {Flow::call, 0};
    if (f.op == 2)
        return {Flow::jump, far_target};
    if (f.op == 3)
        return {Flow::call, far_target};
    if (f.op == 1 || (f.op >= 4 && f.op <= 7))
        return {Flow::jump, is_branch_taken(f, state) ? pc + 4 + (f.extended << 2) : pc + 8};
    return {};
}

void forget_after_call(ProgramState &state) {
    constexpr std::array<int, 16> caller_saved = {2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 24, 25};
    for (const int number : caller_saved)
        state.set(number, std::nullopt);
}

enum class WalkEnd { at_call, at_return };
std::optional<ProgramState> walk(const ProgramImage &image, const WalkStart &start, WalkEnd end,
                                 const std::function<bool(const ProgramCall &)> &stops) {
    ProgramState state(image);
    state.set(static_cast<int>(Register::sp), stack_address);
    for (const SeededRegister &seed : start.seeds)
        state.set(static_cast<int>(seed.name), seed.value);
    u32 pc = start.entry;
    for (int i = 0; i < most_steps; ++i) {
        const auto word = image.word_at(pc);
        if (!word)
            return std::nullopt;
        const Step step = step_at(*word, pc, state);
        if (step.flow == Flow::none) {
            state.execute(*word);
            pc += 4;
            continue;
        }
        if (const auto delay = image.word_at(pc + 4))
            state.execute(*delay);
        if (step.flow == Flow::call) {
            if (end == WalkEnd::at_call && stops({pc, step.target}))
                return state;
            forget_after_call(state);
        }
        if (step.flow == Flow::leave && start.path == WalkPath::followed)
            return end == WalkEnd::at_return ? std::optional(state) : std::nullopt;
        pc = step.flow == Flow::jump && start.path == WalkPath::followed ? step.target : pc + 8;
    }
    return std::nullopt;
}

// Known when both are.
template <typename Compute>
std::optional<u32> both(std::optional<u32> a, std::optional<u32> b, Compute compute) {
    return a && b ? std::optional<u32>(compute(*a, *b)) : std::nullopt;
}
} // namespace

ProgramImage::ProgramImage(std::vector<u8> file) : file_(std::move(file)) {
    if (file_.size() < header_bytes) {
        file_.clear();
        return;
    }
    base_ = 0; // the header's own word is read as a file offset
    base_ = word_at(text_address_at).value_or(0) - static_cast<u32>(header_bytes);
}

std::optional<u8> ProgramImage::byte_at(u32 address) const {
    const u32 offset = address - base_;
    return address >= base_ && offset < file_.size() ? std::optional(file_[offset]) : std::nullopt;
}

std::optional<u32> ProgramImage::word_at(u32 address) const {
    u32 word = 0;
    for (u32 i = 0; i < 4; ++i) {
        const auto byte = byte_at(address + i);
        if (!byte)
            return std::nullopt;
        word |= u32{*byte} << (8 * i);
    }
    return word;
}

std::optional<u32> ProgramState::get(int number) const {
    return number == 0 ? std::optional<u32>(0) : registers_[static_cast<std::size_t>(number)];
}

void ProgramState::set(int number, std::optional<u32> value) {
    if (number != 0)
        registers_[static_cast<std::size_t>(number)] = value;
}

std::optional<u8> ProgramState::byte_at(u32 address) const {
    const auto at = written_.find(address);
    return at != written_.end() ? std::optional(at->second) : image_->byte_at(address);
}

std::optional<u16> ProgramState::half_at(u32 address) const {
    const auto low = byte_at(address), high = byte_at(address + 1);
    return low && high ? std::optional(static_cast<u16>(*low | (*high << 8))) : std::nullopt;
}

std::optional<u32> ProgramState::word_at(u32 address) const {
    return both(half_at(address), half_at(address + 2), [](u32 low, u32 high) { return low | (high << 16); });
}

void ProgramState::execute(u32 instruction) {
    const Fields f(instruction);
    const auto left = get(f.rs);
    const auto with_left = [&](auto compute) { set(f.rt, left ? std::optional<u32>(compute(*left)) : std::nullopt); };
    switch (f.op) {
    case 0: execute_on_registers(instruction); return;
    case 9: with_left([&](u32 a) { return a + f.extended; }); return;
    case 10: with_left([&](u32 a) { return u32{static_cast<s32>(a) < static_cast<s32>(f.extended)}; }); return;
    case 11: with_left([&](u32 a) { return u32{a < f.extended}; }); return;
    case 12: with_left([&](u32 a) { return a & f.immediate; }); return;
    case 13: with_left([&](u32 a) { return a | f.immediate; }); return;
    case 14: with_left([&](u32 a) { return a ^ f.immediate; }); return;
    case 15: set(f.rt, f.immediate << 16); return;
    case 16:
    case 18: set(f.rt, std::nullopt); return; // from a coprocessor
    default: break;
    }
    const bool is_load = f.op >= 32 && f.op <= 38, is_store = f.op >= 40 && f.op <= 46;
    if (left && (is_load || is_store))
        execute_on_memory(instruction, *left + f.extended);
    else if (is_load)
        set(f.rt, std::nullopt);
}

void ProgramState::execute_on_registers(u32 instruction) {
    const Fields f(instruction);
    const auto a = get(f.rs), b = get(f.rt);
    const auto of_both = [&](auto compute) { set(f.rd, both(a, b, compute)); };
    const auto shifted = [&](auto compute) { set(f.rd, b ? std::optional<u32>(compute(*b)) : std::nullopt); };
    switch (f.function) {
    case 0: shifted([&](u32 x) { return x << f.shift; }); return;
    case 2: shifted([&](u32 x) { return x >> f.shift; }); return;
    case 3: shifted([&](u32 x) { return static_cast<u32>(static_cast<s32>(x) >> f.shift); }); return;
    case 33: of_both([](u32 x, u32 y) { return x + y; }); return;
    case 35: of_both([](u32 x, u32 y) { return x - y; }); return;
    case 36: of_both([](u32 x, u32 y) { return x & y; }); return;
    case 37: of_both([](u32 x, u32 y) { return x | y; }); return;
    case 42: of_both([](u32 x, u32 y) { return u32{static_cast<s32>(x) < static_cast<s32>(y)}; }); return;
    case 43: of_both([](u32 x, u32 y) { return u32{x < y}; }); return;
    case 17:
    case 19:
    case 24:
    case 25:
    case 26:
    case 27: return; // only the multiply unit's own registers
    default: set(f.rd, std::nullopt); return;
    }
}

void ProgramState::execute_on_memory(u32 instruction, u32 address) {
    const Fields f(instruction);
    const u32 word_address = address & ~3U;
    const int within = static_cast<int>(address & 3);
    const auto loaded = [&](auto value, auto extend) {
        set(f.rt, value ? std::optional<u32>(static_cast<u32>(extend(*value))) : std::nullopt);
    };
    switch (f.op) {
    case 32: loaded(byte_at(address), [](u8 x) { return static_cast<s32>(static_cast<s8>(x)); }); return;
    case 36: loaded(byte_at(address), [](u8 x) { return x; }); return;
    case 33: loaded(half_at(address), [](u16 x) { return static_cast<s32>(static_cast<s16>(x)); }); return;
    case 37: loaded(half_at(address), [](u16 x) { return x; }); return;
    case 35: set(f.rt, word_at(address)); return;
    case 34: load_part(f.rt, word_address, 0, within + 1, 24 - (8 * within)); return; // lwl
    case 38: load_part(f.rt, word_address, within, 4 - within, 0); return;            // lwr
    case 40: write(address, get(f.rt), 1); return;
    case 41: write(address, get(f.rt), 2); return;
    case 43: write(address, get(f.rt), 4); return;
    case 42: { // swl: the register's high end, down to the word's start
        const auto value = get(f.rt);
        write(word_address, value ? std::optional(*value >> (24 - (8 * within))) : std::nullopt, within + 1);
        return;
    }
    case 46: write(address, get(f.rt), 4 - within); return; // swr
    default: return;
    }
}

// The word's bytes from first_byte, into the register from the bit shift up.
void ProgramState::load_part(int target, u32 word_address, int first_byte, int bytes, int shift) {
    u32 value = get(target).value_or(0);
    for (int i = 0; i < bytes; ++i) {
        const auto byte = byte_at(word_address + static_cast<u32>(first_byte + i));
        if (!byte) {
            set(target, std::nullopt);
            return;
        }
        const int at = shift + (8 * i);
        value = (value & ~(0xFFU << at)) | (u32{*byte} << at);
    }
    set(target, value);
}

void ProgramState::write(u32 address, std::optional<u32> value, int bytes) {
    for (int i = 0; i < bytes; ++i)
        if (value)
            written_[address + static_cast<u32>(i)] = static_cast<u8>(*value >> (8 * i));
        else
            written_.erase(address + static_cast<u32>(i));
}

std::optional<ProgramState> walk_to_call(const ProgramImage &image, const WalkStart &start,
                                         const std::function<bool(const ProgramCall &)> &stops) {
    return walk(image, start, WalkEnd::at_call, stops);
}

std::optional<ProgramState> walk_to_return(const ProgramImage &image, const WalkStart &start) {
    return walk(image, start, WalkEnd::at_return, {});
}

std::optional<u32> routine_of(const ProgramImage &image, u32 address) {
    constexpr u32 farthest = 0x4000, open_frame = 0x27BD8000, open_frame_mask = 0xFFFF8000; // addiu sp, sp, -n
    for (u32 back = 0; back < farthest; back += 4)
        if (const auto word = image.word_at(address - back); word && (*word & open_frame_mask) == open_frame)
            return address - back;
    return std::nullopt;
}
} // namespace kf::text
