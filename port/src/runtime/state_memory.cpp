#include "machine_part.h"
#include "runtime.h"
#include "state_memory.h"

#include <kf/platform/state_routines.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace kf::psx {
namespace {
struct Region {
    std::string name; // for a message
    char *start, *stop;
};
constexpr std::size_t region_count = 2 + 2 * area_module_count + 1;
using Regions = std::array<Region, region_count>;
// A region's place in this table is its number in the file: GAME's globals,
// its region modules', the heap.
Regions regions() {
    Regions all;
    std::size_t next = 0;
    const auto add = [&](const std::string &name, const LinkedGlobals &globals) {
        all[next++] = {name + " data", globals.data.start, globals.data.stop};
        all[next++] = {name + " bss", globals.bss.start, globals.bss.stop};
    };
    add("GAME", program_globals(Program::Game));
    for (std::size_t region = 0; region < area_module_count; ++region)
        add("region " + std::to_string(region), area_module_globals(region));
    const std::span<unsigned char> heap = heap_bytes();
    char *const heap_start = reinterpret_cast<char *>(heap.data());
    all[next] = {"heap", heap_start, heap_start + heap.size()};
    return all;
}

std::size_t size_of(const Region &region) { return static_cast<std::size_t>(region.stop - region.start); }

using Word = std::uintptr_t;
constexpr std::size_t word_bytes = sizeof(Word);

// The sections hold the sanitizer's redzones between variables, so they are
// read and written without it.
__attribute__((no_sanitize("address"))) Word read_word(const char *at) {
    Word word = 0;
    __builtin_memcpy_inline(&word, at, word_bytes);
    return word;
}
__attribute__((no_sanitize("address"))) void write_word(char *at, Word word) {
    __builtin_memcpy_inline(at, &word, word_bytes);
}
__attribute__((no_sanitize("address"))) void copy_bytes(char *to, const char *from, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i)
        to[i] = from[i];
}

__attribute__((no_sanitize("address"))) void write_changed(char *to, const char *from, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i)
        if (to[i] != from[i])
            to[i] = from[i];
}

bool within(Word address, const char *start, const char *stop) {
    return address >= reinterpret_cast<Word>(start) && address < reinterpret_cast<Word>(stop);
}
bool in_program(Word address) {
    static const LinkedSection program = linked_program();
    return within(address, program.start, program.stop);
}

struct Fixed { // what stays where the linker put it
    std::unordered_map<Word, SavedAddress> saved_of;
    std::unordered_map<std::uint64_t, void *> linked_at; // by region and offset
    std::unordered_map<u32, void *> routine_named;       // by its name's hash
};
Fixed fixed;

std::uint64_t place_key(SavedAddress saved) { return std::uint64_t{saved.region} << 32 | saved.offset; }

// 32-bit FNV-1a.
u32 name_hash(std::string_view name) {
    u32 hash = 0x811c9dc5u;
    for (const char c : name)
        hash = (hash ^ static_cast<unsigned char>(c)) * 0x01000193u;
    return hash;
}

// The region address is in, or just past the end of; region_count for none.
std::size_t region_of(Word address, const Regions &all) {
    for (std::size_t i = 0; i < all.size(); ++i)
        if (within(address, all[i].start, all[i].stop))
            return i;
    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i].start != all[i].stop && address == reinterpret_cast<Word>(all[i].stop))
            return i;
    return all.size();
}

std::optional<SavedAddress> save_word(Word address, const Regions &all) {
    if (address == 0)
        return SavedAddress{};
    if (const std::size_t region = region_of(address, all); region < all.size())
        return SavedAddress{AddressKind::memory, static_cast<u16>(region),
                            static_cast<u32>(address - reinterpret_cast<Word>(all[region].start))};
    const auto known = fixed.saved_of.find(address);
    return known == fixed.saved_of.end() ? std::nullopt : std::optional(known->second);
}

// A pointer in a region: where it is and what at.
struct Link {
    u32 at;
    u32 unused;
    SavedAddress to;
};
static_assert(sizeof(Link) == 16);

std::string unknown_pointer(const Region &region, std::size_t at, Word address) {
    std::array<char, 160> text{};
    std::snprintf(text.data(), text.size(), "%s+0x%zx points at the program's +0x%zx, which has no name in a state",
                  region.name.c_str(), at, static_cast<std::size_t>(address - reinterpret_cast<Word>(linked_program().start)));
    return text.data();
}

std::string capture_region(const Region &region, const Regions &all,
                           verdite::ByteWriter &out) {
    const std::size_t size = size_of(region);
    std::vector<char> bytes(size);
    copy_bytes(bytes.data(), region.start, size);
    std::vector<Link> links;
    const std::size_t first = (word_bytes - reinterpret_cast<Word>(region.start) % word_bytes) % word_bytes;
    for (std::size_t at = first; at + word_bytes <= size; at += word_bytes) {
        const Word word = read_word(region.start + at);
        if (!in_program(word) && !within(word, all.back().start, all.back().stop + 1))
            continue;
        const auto saved = save_word(word, all);
        if (!saved)
            return unknown_pointer(region, at, word);
        links.push_back({static_cast<u32>(at), 0, *saved});
        write_word(bytes.data() + at, 0);
    }
    out.value(static_cast<std::uint64_t>(size));
    out.list(std::span<const Link>(links));
    out.bytes(std::as_bytes(std::span(bytes)));
    return "";
}

std::string capture_memory(verdite::ByteWriter &out) {
    if constexpr (word_bytes < sizeof(std::uint64_t))
        return "save states need the 64-bit build";
    const auto all = regions();
    for (const Region &region : all)
        if (std::string problem = capture_region(region, all, out); !problem.empty())
            return problem;
    return "";
}

struct ReadLink {
    u32 at;
    Word address;
};
struct ReadRegion {
    char *start;
    std::span<const std::byte> bytes; // borrowed from the state
    std::vector<ReadLink> links;
};

std::optional<ReadRegion> read_region(const Region &region, verdite::ByteReader &in) {
    const std::size_t size = size_of(region);
    if (in.value<std::uint64_t>() != size)
        return std::nullopt;
    const auto links = in.list<Link>(size / word_bytes);
    const auto bytes = in.bytes(size);
    if (!links || !bytes)
        return std::nullopt;
    ReadRegion read{region.start, *bytes, {}};
    for (const Link &link : *links) {
        const auto address = address_load(link.to, 0);
        const bool aligned = (reinterpret_cast<Word>(region.start) + link.at) % word_bytes == 0;
        if (!address || !aligned || size < word_bytes || link.at > size - word_bytes)
            return std::nullopt;
        read.links.push_back({link.at, reinterpret_cast<Word>(*address)});
    }
    return read;
}

std::function<void()> read_memory(verdite::ByteReader &in) {
    std::vector<ReadRegion> read;
    for (const Region &region : regions()) {
        auto one = read_region(region, in);
        if (!one)
            return nullptr;
        read.push_back(std::move(*one));
    }
    return [read = std::move(read)] {
        for (const ReadRegion &region : read) {
            copy_bytes(region.start, reinterpret_cast<const char *>(region.bytes.data()), region.bytes.size());
            for (const ReadLink &link : region.links)
                write_word(region.start + link.at, link.address);
        }
    };
}
} // namespace

const MachinePart memory_part = {"memory", capture_memory, read_memory};

MemoryCopy::MemoryCopy() {
    for (const Region &region : regions()) {
        const std::size_t before = bytes_.size(), size = size_of(region);
        bytes_.resize(before + size);
        copy_bytes(bytes_.data() + before, region.start, size);
    }
}

void MemoryCopy::put_back() const {
    const char *from = bytes_.data();
    for (const Region &region : regions()) {
        const std::size_t size = size_of(region);
        write_changed(region.start, from, size);
        from += size;
    }
}

void state_memory_start() {
    fixed = {};
    int count = 0;
    const KfStateRoutine *routines = kf_game_state_routines(&count);
    for (const KfStateRoutine &routine : std::span(routines, static_cast<std::size_t>(count))) {
        const u32 hash = name_hash(routine.name);
        const Word address = reinterpret_cast<Word>(routine.address);
        if (!fixed.routine_named.emplace(hash, reinterpret_cast<void *>(routine.address)).second)
            std::fprintf(stderr, "kf2: two state routines share a hash: %s\n", routine.name);
        fixed.saved_of.emplace(address, SavedAddress{AddressKind::routine, 0, hash});
    }
    const auto all = regions();
    for (std::size_t i = 0; i < all.size(); ++i) {
        const std::size_t size = size_of(all[i]);
        const std::size_t first = (word_bytes - reinterpret_cast<Word>(all[i].start) % word_bytes) % word_bytes;
        for (std::size_t at = first; at + word_bytes <= size; at += word_bytes) {
            const Word word = read_word(all[i].start + at);
            if (!in_program(word) || region_of(word, all) < all.size())
                continue;
            const SavedAddress saved{AddressKind::linked, static_cast<u16>(i), static_cast<u32>(at)};
            void *target = nullptr;
            std::memcpy(static_cast<void *>(&target), &word, sizeof target);
            fixed.linked_at.emplace(place_key(saved), target);
            fixed.saved_of.emplace(word, saved);
        }
    }
}

std::optional<SavedAddress> address_save(const void *address) {
    return save_word(reinterpret_cast<Word>(address), regions());
}

std::optional<void *> address_load(SavedAddress saved, std::size_t bytes) {
    const auto found = [](const auto &map, auto key) -> std::optional<void *> {
        const auto at = map.find(key);
        return at == map.end() ? std::nullopt : std::optional(at->second);
    };
    switch (saved.kind) {
    case AddressKind::null: return nullptr;
    case AddressKind::memory: {
        const auto all = regions();
        if (saved.region >= all.size() || saved.offset > size_of(all[saved.region]) ||
            size_of(all[saved.region]) - saved.offset < bytes)
            return std::nullopt;
        return all[saved.region].start + saved.offset;
    }
    case AddressKind::linked: return found(fixed.linked_at, place_key(saved));
    case AddressKind::routine: return found(fixed.routine_named, saved.offset);
    }
    return std::nullopt;
}
} // namespace kf::psx
