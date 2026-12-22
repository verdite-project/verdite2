#ifndef VERDITE_BYTE_STREAM_H
#define VERDITE_BYTE_STREAM_H
// Bytes written in order and read back in the same order, for a save state's
// blocks. A reader never reads past its bytes: once a read asks for more than
// is left, that read and every later one fails. Values are in the machine's
// own byte order and layout.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace verdite {

class ByteWriter {
  public:
    void bytes(std::span<const std::byte> bytes) { out_.insert(out_.end(), bytes.begin(), bytes.end()); }
    template <typename T>
    void value(const T &value) {
        static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>);
        bytes(std::as_bytes(std::span(&value, 1)));
    }
    // A count, then the items; read back with ByteReader::list.
    template <typename T>
    void list(std::span<const T> items) {
        static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>);
        value(static_cast<std::uint32_t>(items.size()));
        bytes(std::as_bytes(items));
    }
    std::vector<std::byte> take() { return std::move(out_); }

  private:
    std::vector<std::byte> out_;
};

class ByteReader {
  public:
    explicit ByteReader(std::span<const std::byte> bytes) : left_(bytes) {}

    // The next size bytes, borrowed from what the reader was given.
    std::optional<std::span<const std::byte>> bytes(std::size_t size) {
        if (failed_ || size > left_.size()) {
            failed_ = true;
            return std::nullopt;
        }
        const auto taken = left_.first(size);
        left_ = left_.subspan(size);
        return taken;
    }
    template <typename T>
    std::optional<T> value() {
        static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>);
        const auto from = bytes(sizeof(T));
        if (!from)
            return std::nullopt;
        T value;
        std::memcpy(&value, from->data(), sizeof value);
        return value;
    }
    // Nothing when it holds more than most items.
    template <typename T>
    std::optional<std::vector<T>> list(std::size_t most) {
        static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>);
        const auto count = value<std::uint32_t>();
        if (!count || *count > most || *count > left_.size() / sizeof(T)) {
            failed_ = true;
            return std::nullopt;
        }
        std::vector<T> items(*count);
        const auto from = bytes(*count * sizeof(T));
        if (!from)
            return std::nullopt;
        if (!from->empty())
            std::memcpy(items.data(), from->data(), from->size());
        return items;
    }
    // Everything was read, and nothing failed.
    bool done() const { return !failed_ && left_.empty(); }

  private:
    std::span<const std::byte> left_;
    bool failed_ = false;
};

} // namespace verdite

#endif // VERDITE_BYTE_STREAM_H
