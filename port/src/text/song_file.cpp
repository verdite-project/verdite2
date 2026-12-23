#include <kf/text/song_file.h>

#include <algorithm>
#include <string_view>

namespace kf::text {
namespace {
bool has_id(std::span<const u8> file, std::size_t at, std::string_view id) {
    return at + id.size() <= file.size() &&
           std::ranges::equal(file.subspan(at, id.size()), id, {}, [](u8 byte) { return static_cast<char>(byte); });
}

std::size_t half_at(std::span<const u8> file, std::size_t at) {
    return file[at] | (std::size_t{file[at + 1]} << 8);
}

// Past the TIM pictures at the file's front.
std::size_t after_pictures(std::span<const u8> file) {
    constexpr std::size_t tim_id = 0x10, header = 8, has_palette = 8;
    const auto long_at = [file](std::size_t at) { return half_at(file, at) | (half_at(file, at + 2) << 16); };
    std::size_t at = 0;
    while (at + (2 * header) <= file.size() && long_at(at) == tim_id) {
        std::size_t next = at + header;
        for (int parts = (long_at(at + 4) & has_palette) != 0 ? 2 : 1; parts > 0; --parts) {
            if (next + 4 > file.size() || long_at(next) == 0)
                return file.size();
            next += long_at(next);
        }
        at = next;
    }
    return at;
}

// Where the samples end, by the counts the sound library goes by, so that what
// it reads is in the file; nothing when it is not.
struct Bank {
    std::size_t samples_at, end;
};
std::optional<Bank> bank_at(std::span<const u8> file, std::size_t start) {
    constexpr std::size_t programs_at = 0x12, samples_at = 0x16, fixed_bytes = 32 + (128 * 16), tones_bytes = 512;
    constexpr std::size_t most_programs = 128, most_samples = 255, sizes_bytes = 512, size_unit = 8;
    if (!has_id(file, start, "pBAV") || file.size() - start < fixed_bytes)
        return std::nullopt;
    const std::size_t programs = half_at(file, start + programs_at), samples = half_at(file, start + samples_at);
    const std::size_t sizes_at = start + fixed_bytes + (programs * tones_bytes);
    if (programs > most_programs || samples > most_samples || sizes_at + sizes_bytes > file.size())
        return std::nullopt;
    Bank bank{sizes_at + sizes_bytes, sizes_at + sizes_bytes};
    for (std::size_t i = 1; i <= samples; ++i)
        bank.end += size_unit * half_at(file, sizes_at + (2 * i));
    return bank.end <= file.size() ? std::optional(bank) : std::nullopt;
}
} // namespace

std::optional<SongLayout> song_layout(std::span<const u8> file, int number) {
    const std::size_t start = after_pictures(file);
    const auto bank = start < file.size() ? bank_at(file, start) : std::nullopt;
    if (!bank)
        return std::nullopt;
    for (std::size_t at = bank->end; at < file.size(); ++at)
        if (has_id(file, at, "pQES") && number-- == 0)
            return SongLayout{start, bank->samples_at, at};
    return std::nullopt;
}
} // namespace kf::text
