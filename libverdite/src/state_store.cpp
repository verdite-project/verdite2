#include <verdite/quick_history.h>
#include <verdite/state_store.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <mutex>
#include <string_view>
#include <system_error>
#include <utility>

#if defined(__unix__) || defined(__APPLE__)
#include <unistd.h>
#endif

namespace verdite {
namespace {
namespace fs = std::filesystem;
constexpr const char *extension = ".state";
constexpr std::size_t most_file_bytes = std::size_t{64} << 20;

struct FileCloser {
    void operator()(std::FILE *file) const { std::fclose(file); } // for reading: nothing to lose
};
using File = std::unique_ptr<std::FILE, FileCloser>;

fs::path history_folder(const fs::path &folder) { return folder / "history"; }

fs::path path_of(const fs::path &folder, StatePlace place) {
    if (place.kind == StatePlace::Kind::slot)
        return folder / ("slot" + std::to_string(place.number) + extension);
    std::array<char, 16> name{};
    std::snprintf(name.data(), name.size(), "%06d", place.number);
    return history_folder(folder) / (std::string(name.data()) + extension);
}

// At most most_bytes of the file; nothing when it cannot be read.
std::optional<std::vector<std::byte>> read_file(const fs::path &path, std::size_t most_bytes) {
    const File file(std::fopen(path.string().c_str(), "rb"));
    std::error_code error;
    const std::uintmax_t size = fs::file_size(path, error);
    if (!file || error)
        return std::nullopt;
    std::vector<std::byte> bytes(static_cast<std::size_t>(std::min<std::uintmax_t>(size, most_bytes)));
    if (std::fread(bytes.data(), 1, bytes.size(), file.get()) != bytes.size())
        return std::nullopt;
    return bytes;
}

// On the disk before the rename that makes it the state: a power cut leaves the old one.
bool flush_to_disk(std::FILE *file) {
    if (std::fflush(file) != 0)
        return false;
#if defined(__unix__) || defined(__APPLE__)
    return fsync(fileno(file)) == 0;
#else
    return true;
#endif
}

// Why the file could not be written, or nothing.
std::string replace_file(const fs::path &path, std::span<const std::byte> bytes) {
    fs::path part = path;
    part += ".part";
    std::FILE *file = std::fopen(part.string().c_str(), "wb");
    if (!file)
        return "the file could not be made";
    const bool written = std::fwrite(bytes.data(), 1, bytes.size(), file) == bytes.size() && flush_to_disk(file);
    const bool closed = std::fclose(file) == 0;
    std::error_code error;
    if (written && closed)
        fs::rename(part, path, error);
    if (written && closed && !error)
        return "";
    fs::remove(part, error);
    return "the file could not be written";
}

std::optional<StateLabel> label_in(const fs::path &path) {
    const auto bytes = read_file(path, state_label_reach);
    return bytes ? state_file_label(*bytes) : std::nullopt;
}

// The history's entries, newest first.
std::vector<int> history_numbers(const fs::path &folder) {
    std::vector<int> numbers;
    std::error_code error;
    for (fs::directory_iterator entry(history_folder(folder), error), end; !error && entry != end; entry.increment(error)) {
        if (entry->path().extension() != extension)
            continue;
        const std::string stem = entry->path().stem().string();
        int number = 0;
        const auto read = std::from_chars(stem.data(), stem.data() + stem.size(), number);
        if (read.ec == std::errc() && read.ptr == stem.data() + stem.size() && number > 0)
            numbers.push_back(number);
    }
    std::ranges::sort(numbers, std::greater<>());
    return numbers;
}

template <typename Number>
Number number_in(const StateLabel &label, const std::string &key) {
    Number number = 0;
    if (const auto at = label.find(key); at != label.end())
        std::from_chars(at->second.data(), at->second.data() + at->second.size(), number);
    return number;
}

void thin_history(const fs::path &folder) {
    const std::vector<int> numbers = history_numbers(folder);
    std::vector<QuickHistoryEntry> entries;
    entries.reserve(numbers.size());
    for (const int number : numbers) {
        const StateLabel label =
            label_in(path_of(folder, {StatePlace::Kind::history, number})).value_or(StateLabel{});
        entries.push_back({number_in<std::int64_t>(label, "time"), number_in<int>(label, "map")});
    }
    const std::vector<bool> keep = quick_history_keep(entries);
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        std::error_code error; // one that stays is tried again at the next save
        if (!keep[i])
            fs::remove(path_of(folder, {StatePlace::Kind::history, numbers[i]}), error);
    }
}

std::string write_state(const fs::path &folder, int slot, const StateFile &state) {
    std::error_code error;
    fs::create_directories(history_folder(folder), error);
    if (error)
        return "the folder could not be made";
    const std::vector<std::byte> bytes = state_file_pack(state);
    if (std::string problem = replace_file(path_of(folder, {StatePlace::Kind::slot, slot}), bytes); !problem.empty())
        return problem;
    const std::vector<int> numbers = history_numbers(folder);
    const int next = numbers.empty() ? 1 : numbers.front() + 1;
    std::string problem = replace_file(path_of(folder, {StatePlace::Kind::history, next}), bytes);
    thin_history(folder);
    return problem;
}
} // namespace

struct StateStore::Results {
    std::mutex mutex;
    std::vector<Written> written; // behind mutex
};

StateStore::StateStore(fs::path folder) : folder_(std::move(folder)), results_(std::make_shared<Results>()) {}

StateStore::~StateStore() {
    if (writing_.valid())
        writing_.wait();
}

// On a thread of its own, after the write before it.
void StateStore::queue(std::optional<int> slot, std::function<std::string()> write) {
    writing_ = std::async(std::launch::async,
                          [results = results_, before = writing_, slot, write = std::move(write)] {
                              if (before.valid())
                                  before.wait();
                              Written written{slot, write()};
                              const std::scoped_lock lock(results->mutex);
                              results->written.push_back(std::move(written));
                          })
                   .share();
}

void StateStore::save(int slot, StateFile state) {
    queue(slot, [folder = folder_, slot, state = std::move(state)] { return write_state(folder, slot, state); });
}

void StateStore::save_file(fs::path path, StateFile state) {
    queue(std::nullopt,
          [path = std::move(path), state = std::move(state)] { return replace_file(path, state_file_pack(state)); });
}

std::vector<StateStore::Written> StateStore::take_written() {
    const std::scoped_lock lock(results_->mutex);
    return std::exchange(results_->written, {});
}

void StateStore::finish() {
    if (writing_.valid())
        writing_.wait();
}

StateFileRead StateStore::load(StatePlace place) {
    finish();
    const auto bytes = read_file(path_of(folder_, place), most_file_bytes);
    if (!bytes)
        return {std::nullopt, "the file could not be read"};
    return state_file_unpack(*bytes);
}

std::optional<StateLabel> StateStore::label(StatePlace place) const { return label_in(path_of(folder_, place)); }

std::vector<StatePlace> StateStore::history() const {
    std::vector<StatePlace> places;
    for (const int number : history_numbers(folder_))
        places.push_back({StatePlace::Kind::history, number});
    return places;
}

} // namespace verdite
