#ifndef VERDITE_STATE_FILE_H
#define VERDITE_STATE_FILE_H
// One save state as a file: a label a menu can read alone (what it was made
// with, where the player stood), then named blocks, then a hash of everything
// before it. A file cut short, with any byte changed, or of a later format is
// refused whole. Knows nothing of what the blocks hold.
//
//     "VERDSTAT"  u32 format
//     u32 n       n bytes: the label, one key=value a line
//     u32 blocks  each: u32 n, n bytes of name, u64 size, the bytes
//     u64         verdite::trace_hash of all of the above
//
// Little-endian. Verdite2's C# build has a file of the same shape, with other
// blocks: neither loads the other's.
#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace verdite {

using StateLabel = std::map<std::string, std::string>;

struct StateBlock {
    std::string name;
    std::vector<std::byte> bytes;
};

struct StateFile {
    StateLabel label; // no line breaks in either half, no '=' in a key
    std::vector<StateBlock> blocks;
};

std::vector<std::byte> state_file_pack(const StateFile &state);

struct StateFileRead {
    std::optional<StateFile> state;
    std::string problem; // why there is none: "the file is damaged"
};
StateFileRead state_file_unpack(std::span<const std::byte> file);

// The label alone, unchecked against the hash: for a list of states. file may
// be only the first state_label_reach bytes. Nothing when it is not a state.
inline constexpr std::size_t state_label_reach = (std::size_t{1} << 16) + 16;
std::optional<StateLabel> state_file_label(std::span<const std::byte> file);

} // namespace verdite

#endif // VERDITE_STATE_FILE_H
