#include <kf/platform/zip_entry.h>

#include <zlib.h>

#include <algorithm>

namespace kf {
namespace {
constexpr u32 end_id = 0x06054B50, listed_id = 0x02014B50, stored_id = 0x04034B50;
constexpr std::size_t end_bytes = 22, listed_bytes = 46, stored_bytes = 30; // before the names

u32 number(std::span<const u8> bytes, std::size_t at, std::size_t width) {
    u32 value = 0;
    for (std::size_t i = 0; i < width; ++i)
        value |= static_cast<u32>(bytes[at + i]) << (8 * i);
    return value;
}

struct ListedFile {
    u32 flags, method, crc, packed_bytes, bytes, at;
};

// Where the list of files starts: named by a record at the end, after which only a comment may come.
std::optional<std::size_t> find_list(std::span<const u8> zip) {
    constexpr std::size_t longest_comment = 0xFFFF;
    if (zip.size() < end_bytes)
        return std::nullopt;
    const std::size_t last = zip.size() - end_bytes, first = last - std::min(last, longest_comment);
    for (std::size_t at = last + 1; at-- > first;)
        if (number(zip, at, 4) == end_id)
            return number(zip, at + 16, 4);
    return std::nullopt;
}

std::optional<ListedFile> find_file(std::span<const u8> zip, std::string_view name) {
    std::size_t at = find_list(zip).value_or(zip.size());
    while (at <= zip.size() && zip.size() - at >= listed_bytes && number(zip, at, 4) == listed_id) {
        const std::size_t name_bytes = number(zip, at + 28, 2);
        const std::size_t whole = listed_bytes + name_bytes + number(zip, at + 30, 2) + number(zip, at + 32, 2);
        if (zip.size() - at < whole)
            return std::nullopt;
        if (std::ranges::equal(zip.subspan(at + listed_bytes, name_bytes), name,
                               [](u8 byte, char c) { return byte == static_cast<u8>(c); }))
            return ListedFile{number(zip, at + 8, 2),  number(zip, at + 10, 2), number(zip, at + 16, 4),
                              number(zip, at + 20, 4), number(zip, at + 24, 4), number(zip, at + 42, 4)};
        at += whole;
    }
    return std::nullopt;
}

class Inflater {
public:
    Inflater() : ready_(inflateInit2(&stream_, -MAX_WBITS) == Z_OK) {} // no zlib header in a zip
    ~Inflater() {
        if (ready_)
            inflateEnd(&stream_);
    }
    Inflater(const Inflater &) = delete;
    Inflater &operator=(const Inflater &) = delete;

    // False unless packed is exactly to's bytes.
    bool unpack(std::span<const u8> packed, std::string &to) {
        if (!ready_)
            return false;
        stream_.next_in = const_cast<Bytef *>(packed.data()); // which zlib only reads
        stream_.avail_in = static_cast<uInt>(packed.size());
        stream_.next_out = reinterpret_cast<Bytef *>(to.data());
        stream_.avail_out = static_cast<uInt>(to.size());
        return inflate(&stream_, Z_FINISH) == Z_STREAM_END && stream_.avail_out == 0;
    }

private:
    z_stream stream_{};
    bool ready_;
};
} // namespace

std::optional<std::string> read_zip_entry(std::span<const u8> zip, std::string_view name, std::size_t most_bytes) {
    constexpr u32 encrypted = 1, plain = 0, deflated = 8;
    const auto file = find_file(zip, name);
    if (!file || (file->flags & encrypted) != 0 || file->bytes > most_bytes || file->at > zip.size() ||
        zip.size() - file->at < stored_bytes || number(zip, file->at, 4) != stored_id)
        return std::nullopt;
    const std::size_t start = file->at + stored_bytes + number(zip, file->at + 26, 2) + number(zip, file->at + 28, 2);
    if (start > zip.size() || zip.size() - start < file->packed_bytes)
        return std::nullopt;
    const auto packed = zip.subspan(start, file->packed_bytes);
    std::string bytes;
    if (file->method == plain) {
        bytes.assign(packed.begin(), packed.end());
    } else if (file->method == deflated) {
        bytes.resize(file->bytes);
        if (!Inflater().unpack(packed, bytes))
            return std::nullopt;
    } else {
        return std::nullopt;
    }
    if (bytes.size() != file->bytes ||
        crc32(0, reinterpret_cast<const Bytef *>(bytes.data()), static_cast<uInt>(bytes.size())) != file->crc)
        return std::nullopt;
    return bytes;
}
} // namespace kf
