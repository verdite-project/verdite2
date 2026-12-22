#include <verdite/byte_stream.h>
#include <verdite/state_file.h>
#include <verdite/state_trace.h>

#include <algorithm>
#include <array>
#include <string_view>
#include <utility>

namespace verdite {
namespace {
constexpr std::array<char, 8> magic = {'V', 'E', 'R', 'D', 'S', 'T', 'A', 'T'};
constexpr std::uint32_t format = 1;
constexpr std::size_t most_label_bytes = std::size_t{1} << 16;
constexpr std::size_t most_blocks = 64, most_name_bytes = 64;
constexpr const char *damaged = "the file is damaged";

std::span<const char> characters(std::string_view text) { return {text.data(), text.size()}; }

// The label's lines; what is not key=value is left out.
StateLabel parse_label(std::string_view text) {
    StateLabel label;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        const std::string_view line = text.substr(0, end);
        if (const std::size_t equals = line.find('='); equals != std::string_view::npos && equals > 0)
            label.insert_or_assign(std::string(line.substr(0, equals)), std::string(line.substr(equals + 1)));
        text.remove_prefix(std::min(end + 1, text.size()));
    }
    return label;
}

struct Opening {
    std::optional<StateLabel> label;
    std::string problem;
};

Opening read_opening(ByteReader &in) {
    if (in.value<std::array<char, 8>>() != magic)
        return {std::nullopt, "it is not a save state"};
    const auto written = in.value<std::uint32_t>();
    if (!written)
        return {std::nullopt, damaged};
    if (*written != format)
        return {std::nullopt, "it was made by another version of the port"};
    const auto text = in.list<char>(most_label_bytes);
    if (!text)
        return {std::nullopt, damaged};
    return {parse_label({text->data(), text->size()}), ""};
}

std::optional<std::vector<StateBlock>> read_blocks(ByteReader &in) {
    const auto count = in.value<std::uint32_t>();
    if (!count || *count > most_blocks)
        return std::nullopt;
    std::vector<StateBlock> blocks;
    for (std::uint32_t i = 0; i < *count; ++i) {
        const auto name = in.list<char>(most_name_bytes);
        const auto size = in.value<std::uint64_t>();
        const auto bytes = size ? in.bytes(*size) : std::nullopt;
        if (!name || !bytes)
            return std::nullopt;
        blocks.push_back({std::string(name->begin(), name->end()), {bytes->begin(), bytes->end()}});
    }
    if (!in.done())
        return std::nullopt;
    return blocks;
}
} // namespace

std::vector<std::byte> state_file_pack(const StateFile &state) {
    ByteWriter out;
    out.value(magic);
    out.value(format);
    std::string label;
    for (const auto &[key, value] : state.label)
        label.append(key).append("=").append(value).append("\n");
    out.list(characters(label));
    out.value(static_cast<std::uint32_t>(state.blocks.size()));
    for (const StateBlock &block : state.blocks) {
        out.list(characters(block.name));
        out.value(static_cast<std::uint64_t>(block.bytes.size()));
        out.bytes(block.bytes);
    }
    std::vector<std::byte> file = out.take();
    const std::uint64_t hash = trace_hash(file);
    const auto hash_bytes = std::as_bytes(std::span(&hash, 1));
    file.insert(file.end(), hash_bytes.begin(), hash_bytes.end());
    return file;
}

StateFileRead state_file_unpack(std::span<const std::byte> file) {
    // The opening first: another version's file is said to be that, not damaged.
    if (ByteReader opening(file); true)
        if (Opening read = read_opening(opening); !read.label)
            return {std::nullopt, read.problem};
    const std::size_t hashed = file.size() - sizeof(std::uint64_t); // the opening is longer than a hash
    ByteReader tail(file.subspan(hashed));
    if (tail.value<std::uint64_t>() != trace_hash(file.first(hashed)))
        return {std::nullopt, damaged};
    ByteReader in(file.first(hashed));
    Opening opening = read_opening(in);
    auto blocks = read_blocks(in);
    if (!opening.label || !blocks)
        return {std::nullopt, damaged};
    return {StateFile{std::move(*opening.label), std::move(*blocks)}, ""};
}

std::optional<StateLabel> state_file_label(std::span<const std::byte> file) {
    ByteReader in(file);
    return read_opening(in).label;
}

} // namespace verdite
