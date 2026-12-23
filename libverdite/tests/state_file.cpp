#include <doctest/doctest.h>
#include <verdite/byte_stream.h>
#include <verdite/state_file.h>
#include <verdite/state_store.h>
#include <verdite/state_trace.h>

#include <chrono>
#include <cstring>
#include <fstream>

using namespace verdite;

namespace {
StateFile sample(std::string time = "100", std::string map = "1") {
    StateFile state;
    state.label = {{"time", std::move(time)}, {"map", std::move(map)}};
    state.blocks.push_back({"memory", std::vector<std::byte>(300, std::byte{7})});
    state.blocks.push_back({"empty", {}});
    return state;
}

// The file with its hash made right again, as someone who edits one would.
std::vector<std::byte> rehashed(std::vector<std::byte> file) {
    const std::size_t hashed = file.size() - sizeof(std::uint64_t);
    const std::uint64_t hash = trace_hash(std::span(file).first(hashed));
    std::memcpy(file.data() + hashed, &hash, sizeof hash);
    return file;
}

std::string time_of(const std::optional<StateLabel> &label) { return label.value_or(StateLabel{})["time"]; }

struct Folder {
    std::filesystem::path path =
        std::filesystem::temp_directory_path() /
        ("verdite-states-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~Folder() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};
} // namespace

TEST_CASE("a byte reader stops at the end and stays stopped") {
    ByteWriter out;
    out.value(std::uint32_t{5});
    const auto bytes = out.take();
    ByteReader in(bytes);
    CHECK_FALSE(in.value<std::uint64_t>());
    CHECK_FALSE(in.value<std::uint32_t>());
    CHECK_FALSE(in.done());
}

TEST_CASE("a byte reader's list is no longer than its bytes or its limit") {
    ByteWriter out;
    out.value(std::uint32_t{0xffffffff});
    const auto huge = out.take();
    CHECK_FALSE(ByteReader(huge).list<std::uint64_t>(0xffffffff));
    ByteWriter three;
    three.list(std::span<const int>(std::vector<int>{1, 2, 3}));
    const auto bytes = three.take();
    CHECK_FALSE(ByteReader(bytes).list<int>(2));
    CHECK(ByteReader(bytes).list<int>(3) == std::vector<int>{1, 2, 3});
}

TEST_CASE("a state file reads back as it was packed") {
    const auto file = state_file_pack(sample());
    const StateFileRead read = state_file_unpack(file);
    CHECK(read.problem.empty());
    const StateFile state = read.state.value_or(StateFile{});
    CHECK(state.label == sample().label);
    REQUIRE(state.blocks.size() == 2);
    CHECK(state.blocks[0].name == "memory");
    CHECK(state.blocks[0].bytes == sample().blocks[0].bytes);
    CHECK(state_file_label(file) == sample().label);
}

TEST_CASE("a state file is refused with any byte changed or any length cut") {
    const auto file = state_file_pack(sample());
    for (std::size_t at = 0; at < file.size(); ++at) {
        auto changed = file;
        changed[at] ^= std::byte{0x10};
        CHECK_FALSE(state_file_unpack(changed).state);
        CHECK_FALSE(state_file_unpack(std::span(file).first(at)).state);
    }
}

TEST_CASE("a state file edited and hashed again never reads past its bytes") {
    const auto file = state_file_pack(sample());
    for (std::size_t at = 0; at + sizeof(std::uint64_t) < file.size(); ++at)
        for (const auto flip : {std::byte{0x01}, std::byte{0x80}, std::byte{0xff}}) {
            auto changed = file;
            changed[at] ^= flip;
            (void)state_file_unpack(rehashed(changed)); // refused or read: the sanitizers watch
        }
}

TEST_CASE("another version's state says so") {
    auto file = state_file_pack(sample());
    file[8] = std::byte{2};
    CHECK(state_file_unpack(rehashed(file)).problem == "it was made by another version of the port");
    file[0] = std::byte{'X'};
    CHECK(state_file_unpack(file).problem == "it is not a save state");
}

TEST_CASE("a store keeps a slot and its history") {
    const Folder folder;
    StateStore store(folder.path);
    const StatePlace slot3{StatePlace::Kind::slot, 3};
    CHECK_FALSE(store.label(slot3));
    CHECK_FALSE(store.load(slot3).state);
    store.save(3, sample("100", "1"));
    store.save(3, sample("200", "2"));
    CHECK(time_of(store.load(slot3).state.value_or(StateFile{}).label) == "200");
    CHECK(store.take_written().size() == 2);
    CHECK(store.take_written().empty());
    REQUIRE(store.history().size() == 2);
    CHECK(time_of(store.label(store.history().front())) == "200");
    CHECK(time_of(store.label(store.history().back())) == "100");
    // A file that is not a state is an empty place.
    std::ofstream(folder.path / "slot4.state") << "no";
    CHECK_FALSE(store.label({StatePlace::Kind::slot, 4}));
}

TEST_CASE("a store's history is thinned") {
    const Folder folder;
    StateStore store(folder.path);
    for (int i = 0; i < 8; ++i)
        store.save(0, sample(std::to_string(100 + i), "1")); // one stretch, one map
    store.finish();
    CHECK(store.history().size() == 3);
    CHECK(store.history().front().number == 8);
}

TEST_CASE("a store writes a state to a file of the caller's, outside its slots and history") {
    const Folder folder;
    StateStore store(folder.path);
    std::filesystem::create_directories(folder.path);
    store.save_file(folder.path / "elsewhere.state", sample("300", "3"));
    store.finish();
    const auto written = store.take_written();
    REQUIRE(written.size() == 1);
    CHECK_FALSE(written.front().slot.has_value());
    CHECK(written.front().problem.empty());
    CHECK(std::filesystem::exists(folder.path / "elsewhere.state"));
    CHECK(store.history().empty());
}

TEST_CASE("a store says when it cannot write") {
    const Folder folder;
    std::filesystem::create_directories(folder.path);
    std::ofstream(folder.path / "blocked") << "a file where the folder should be";
    StateStore store(folder.path / "blocked");
    store.save(0, sample());
    store.finish();
    const auto written = store.take_written();
    REQUIRE(written.size() == 1);
    CHECK_FALSE(written.front().problem.empty());
}
