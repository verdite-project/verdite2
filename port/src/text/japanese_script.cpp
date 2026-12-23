#include <kf/text/japanese_font.h>
#include <kf/text/japanese_script.h>
#include <kf/text/program_reader.h>

#include "japanese_program.h"

#include <algorithm>
#include <cstdio>
#include <span>

namespace kf::text {
namespace {
constexpr u8 us_end = 0xFF;
constexpr u16 japanese_end = 0xFFFF;
constexpr u32 most_us_cells = 24, most_codes = 12, most_records = 6;
constexpr u32 destination = 0x7E000000; // where a message builder is told to write

std::uint64_t hash_of(std::span<const u8> bytes) {
    std::uint64_t hash = 0xCBF29CE484222325;
    for (const u8 byte : bytes)
        hash = (hash ^ byte) * 0x100000001B3;
    return hash;
}

std::string hex(u32 address) {
    std::array<char, 16> text{};
    std::snprintf(text.data(), text.size(), "0x%08X", address);
    return text.data();
}

// The cells at an address to the end mark. A lone zero, the letter A, is an
// unused entry of the tables, not a name.
std::optional<LabelCells> us_cells(const ProgramState &state, u32 address) {
    LabelCells cells;
    for (u32 i = 0; i < most_us_cells; ++i) {
        const auto cell = state.byte_at(address + i);
        if (!cell)
            return std::nullopt;
        if (*cell == us_end)
            return cells.empty() || cells == LabelCells{0} ? std::nullopt : std::optional(cells);
        cells.push_back(*cell);
    }
    return std::nullopt;
}

std::optional<JapaneseCodes> codes_at(const ProgramState &state, u32 address, u32 most) {
    JapaneseCodes codes;
    for (u32 i = 0; i < most; ++i) {
        const auto code = state.half_at(address + (2 * i));
        if (!code)
            return std::nullopt;
        if (*code == japanese_end)
            break;
        if ((*code & japanese_cell_mask) >= japanese_cells)
            return std::nullopt;
        codes.push_back(*code);
    }
    return codes.empty() ? std::nullopt : std::optional(codes);
}

std::optional<int> place_at(const ProgramState &state, u32 address) {
    const auto half = state.half_at(address);
    return half ? std::optional<int>(static_cast<s16>(*half)) : std::nullopt;
}

std::optional<PlacedLabel> us_record(const ProgramState &state, u32 address) {
    const auto x = place_at(state, address), y = place_at(state, address + 2);
    auto cells = us_cells(state, address + record_text_at);
    if (!x || !y || !cells)
        return std::nullopt;
    return PlacedLabel{*x, *y, std::move(*cells)};
}

std::optional<JapaneseLine> japanese_record(const ProgramState &state, u32 address) {
    auto codes = codes_at(state, address + record_text_at, most_codes);
    if (!codes)
        return std::nullopt;
    return JapaneseLine{place_at(state, address), place_at(state, address + 2), std::move(*codes)};
}

std::optional<ProgramState> at_call(const ProgramImage &image, const WalkStart &start, u32 call) {
    return walk_to_call(image, start, [call](const ProgramCall &made) { return made.at == call; });
}
} // namespace

// Fills a script from the two programs, table by table.
class JapaneseScriptReader {
public:
    JapaneseScriptReader(ProgramImage us, ProgramImage japanese, bool is_first_release)
        : us_(std::move(us)), japanese_(std::move(japanese)), is_first_release_(is_first_release) {}

    JapaneseScript read() {
        // Words told by their cells alone: the first of a kind stays.
        add_table(names, 0);
        add_table(status_words, 0);
        add_table(option_groups, record_text_at);
        for (const QuestionCall &call : question_calls)
            add_question(call);
        // Labels told by their place as well.
        add_placed_options();
        for (const LabelCall &call : label_calls)
            add_label_call(call);
        for (const ChosenLabelCall &call : chosen_label_calls)
            add_chosen_label(call);
        for (const MessageBuilder &builder : message_builders)
            add_message(builder);
        add_format_box();
        return std::move(script_);
    }

private:
    // Where this Japanese program has what the Best one has at an address.
    u32 japanese_address(u32 best) const {
        if (!is_first_release_)
            return best;
        const auto at = std::ranges::find(moved_in_1995, best, &MovedAddress::best);
        return at != moved_in_1995.end() ? at->first : 0; // 0 is in no program, so its reader finds nothing
    }

    void leave_out(const char *what, u32 us_address) {
        script_.left_out_.push_back(std::string(what) + " " + hex(us_address));
    }

    void add_table(const LabelTable &table, u32 text_at) {
        const ProgramState us(us_), japanese(japanese_);
        const u32 start = japanese_address(table.japanese);
        for (u32 i = 0; i < table.count; ++i) {
            const auto cells = us_cells(us, table.us + (i * table.us_stride) + text_at);
            auto codes = codes_at(japanese, start + (i * table.japanese_stride) + text_at,
                                  (table.japanese_stride - text_at) / 2);
            if (cells && codes)
                script_.words_.try_emplace(*cells, std::vector{JapaneseLine{{}, {}, std::move(*codes)}});
        }
    }

    // The option lists' labels by place too: LOAD on the title menu is not LOAD in DATA.
    void add_placed_options() {
        const ProgramState us(us_), japanese(japanese_);
        const u32 start = japanese_address(option_groups.japanese);
        for (u32 i = 0; i < option_groups.count; ++i) {
            const auto label = us_record(us, option_groups.us + (i * record_bytes));
            auto codes = codes_at(japanese, start + (i * record_bytes) + record_text_at, most_codes);
            if (label && codes)
                script_.placed_.try_emplace(*label, std::vector{JapaneseLine{{}, {}, std::move(*codes)}});
        }
    }

    std::optional<ProgramState> at_us_call(u32 call) const {
        const auto routine = routine_of(us_, call);
        return routine ? at_call(us_, {*routine}, call) : std::nullopt;
    }

    void add_label_call(const LabelCall &call) {
        const auto us = at_us_call(call.us);
        const auto label_at = us ? us->get(Register::a1) : std::nullopt;
        const auto label = label_at ? us_record(*us, *label_at) : std::nullopt;
        std::vector<JapaneseLine> lines;
        bool is_whole = true;
        for (const u32 drawn : call.japanese) {
            if (drawn == 0)
                continue;
            auto line = japanese_line_at(call.japanese_routine, drawn);
            is_whole = is_whole && line;
            if (line)
                lines.push_back(std::move(*line));
        }
        if (label && is_whole)
            script_.placed_.insert_or_assign(*label, std::move(lines));
        else
            leave_out("label", call.us);
    }

    std::optional<JapaneseLine> japanese_line_at(u32 routine, u32 call) const {
        const auto state = at_call(japanese_, {japanese_address(routine)}, japanese_address(call));
        const auto record = state ? state->get(Register::a1) : std::nullopt;
        return record ? japanese_record(*state, *record) : std::nullopt;
    }

    void add_chosen_label(const ChosenLabelCall &call) {
        bool any = false;
        for (const u32 choice : label_choices) {
            const auto us = at_call(us_, {call.us_routine, WalkPath::followed, {{Register::a0, choice}}}, call.us);
            const auto japanese = at_call(japanese_,
                                          {japanese_address(call.japanese_routine), WalkPath::followed,
                                           {{Register::a0, choice}}},
                                          japanese_address(call.japanese));
            const auto us_at = us ? us->get(Register::a1) : std::nullopt;
            const auto japanese_at = japanese ? japanese->get(Register::a1) : std::nullopt;
            const auto label = us_at ? us_record(*us, *us_at) : std::nullopt;
            auto line = japanese_at ? japanese_record(*japanese, *japanese_at) : std::nullopt;
            if (!label || !line)
                continue;
            script_.placed_.insert_or_assign(*label, std::vector{std::move(*line)});
            any = true;
        }
        if (!any)
            leave_out("chosen label", call.us);
    }

    // The two labels of a question move as it draws them, so they are told by their cells.
    void add_question(const QuestionCall &call) {
        const auto us = at_us_call(call.us);
        const auto japanese =
            at_call(japanese_, {japanese_address(call.japanese_routine)}, japanese_address(call.japanese));
        for (const Register argument : {Register::a0, Register::a1}) {
            const auto us_at = us ? us->get(argument) : std::nullopt;
            const auto japanese_at = japanese ? japanese->get(argument) : std::nullopt;
            const auto cells = us_at ? us_cells(*us, *us_at + record_text_at) : std::nullopt;
            auto line = japanese_at ? japanese_record(*japanese, *japanese_at) : std::nullopt;
            if (cells && line)
                script_.words_.try_emplace(*cells, std::vector{JapaneseLine{{}, {}, std::move(line->codes)}});
            else
                leave_out("question", call.us);
        }
    }

    // What a builder writes when it is told to write at destination.
    static std::optional<ProgramState> built(const ProgramImage &image, u32 builder, u32 kind) {
        return walk_to_return(
            image, {builder, WalkPath::followed, {{Register::a0, destination}, {Register::a1, kind}}});
    }

    void add_message(const MessageBuilder &builder) {
        constexpr std::array<u32, 2> kinds = {1, 2}; // of card failure, for the one that asks
        const auto box = message_box(builder);
        for (const u32 kind : kinds) {
            const auto us = built(us_, builder.us, kind);
            const auto japanese = built(japanese_, japanese_address(builder.japanese), kind);
            const auto first = us ? us_record(*us, destination) : std::nullopt;
            std::vector<JapaneseLine> lines;
            for (u32 i = 0; japanese && i < most_records; ++i)
                if (auto line = japanese_record(*japanese, destination + (i * record_bytes)))
                    lines.push_back(std::move(*line));
            if (!us || !first || lines.empty() || !box) {
                leave_out("message", builder.us);
                return;
            }
            script_.placed_.insert_or_assign(*first, std::move(lines));
            script_.message_boxes_.insert_or_assign(*first, *box);
            for (u32 i = 1; i < most_records; ++i)
                if (const auto other = us_record(*us, destination + (i * record_bytes)))
                    script_.placed_.insert_or_assign(*other, std::vector<JapaneseLine>{});
        }
    }

    // The box the Japanese program opens after its first call of a builder.
    std::optional<PanelBox> message_box(const MessageBuilder &builder) const {
        const u32 call = japanese_address(builder.call);
        const u32 after_title = japanese_address(box_after_title), alone = japanese_address(box_alone);
        bool is_past = false, is_after_title = false;
        const auto state = walk_to_call(japanese_, {japanese_address(builder.caller)}, [&](const ProgramCall &made) {
            is_past = is_past || made.at == call;
            is_after_title = made.target == after_title;
            return is_past && (is_after_title || made.target == alone);
        });
        // The box is the arguments after the labels and their count.
        return state ? box_from(*state, is_after_title ? 3 : 2) : std::nullopt;
    }

    // Four arguments of a call from a number: the first four are in registers.
    static std::optional<PanelBox> box_from(const ProgramState &state, int first) {
        std::array<int, 4> values{};
        const auto stack = state.get(Register::sp);
        for (std::size_t i = 0; i < values.size(); ++i) {
            const int number = first + static_cast<int>(i);
            const auto value = number < 4 ? state.get(static_cast<int>(Register::a0) + number)
                               : stack    ? state.word_at(*stack + (4 * static_cast<u32>(number)))
                                          : std::nullopt;
            if (!value || *value > 1024)
                return std::nullopt;
            values[i] = static_cast<int>(*value);
        }
        return PanelBox{values[0], values[1], values[2], values[3]};
    }

    void add_format_box() {
        const auto us = at_us_call(us_format_label_call);
        const auto label_at = us ? us->get(Register::a1) : std::nullopt;
        const auto label = label_at ? us_record(*us, *label_at) : std::nullopt;
        const auto japanese =
            at_call(japanese_, {japanese_address(format_routine)}, japanese_address(format_box_call));
        const auto box = japanese ? box_from(*japanese, 0) : std::nullopt;
        if (label && box)
            script_.message_boxes_.insert_or_assign(*label, *box);
        else
            leave_out("format question's box", us_format_label_call);
    }

    ProgramImage us_, japanese_;
    bool is_first_release_;
    JapaneseScript script_;
};

std::variant<JapaneseScript, std::string> JapaneseScript::read(std::vector<u8> us_program,
                                                               std::vector<u8> japanese_program) {
    const std::uint64_t us = hash_of(us_program), japanese = hash_of(japanese_program);
    if (us != us_program_hash)
        return "the US GAME.EXE is not the one the menus' tables are for";
    if (japanese != best_program_hash && japanese != first_program_hash)
        return "the Japanese GAME.EXE is not one the menus' tables are for";
    return JapaneseScriptReader(ProgramImage(std::move(us_program)), ProgramImage(std::move(japanese_program)),
                                japanese == first_program_hash)
        .read();
}

const std::vector<JapaneseLine> *JapaneseScript::lines(const PlacedLabel &label) const {
    if (const auto placed = placed_.find(label); placed != placed_.end())
        return &placed->second;
    const auto words = words_.find(label.cells);
    return words != words_.end() ? &words->second : nullptr;
}

std::optional<PanelBox> JapaneseScript::message_box(const PlacedLabel &first) const {
    const auto at = message_boxes_.find(first);
    return at != message_boxes_.end() ? std::optional(at->second) : std::nullopt;
}
} // namespace kf::text
