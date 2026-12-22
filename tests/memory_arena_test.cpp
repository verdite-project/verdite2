// Unit tests for GAME's model heap (src/game/memory_arena.cpp, with the port's
// patch): the file is compiled as GAME compiles it, freestanding, in its own
// namespace, with the three things it calls outside itself stubbed.
#include <kf/psx/libc.h>

namespace kf_game {
#include "src/game/memory_arena.cpp"

void cd_request_wait_idle(void) {}
} // namespace kf_game

extern "C" void *kf_psx_malloc(unsigned long) { return nullptr; }
extern "C" void kf_psx_free(void *) {}
extern "C" int puts(const char *text);

namespace {
using namespace kf_game;

int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    puts(what);
    ++failures;
}

constexpr u32 arena_bytes = 8192;
alignas(16) u8 storage[arena_bytes + 64];
u8 *owners[64]; // globals, as in GAME: a block keeps its owner in 32 bits
u8 *extra;

MemoryBlock *arena() { return reinterpret_cast<MemoryBlock *>(storage); }

// Walks the blocks; true when the end marker is met inside the heap.
bool end_intact() {
    const MemoryBlock *block = arena();
    for (int steps = 0; steps < 1000; ++steps) {
        if (reinterpret_cast<const u8 *>(block) < storage || reinterpret_cast<const u8 *>(block) >= storage + arena_bytes)
            return false;
        if (block->kind == MEMORY_BLOCK_END)
            return reinterpret_cast<const u8 *>(block) == storage + arena_bytes - MEMORY_ARENA_END_MARKER_BYTES;
        block = NEXT_BLOCK(block);
    }
    return false;
}

// Fills the heap with owned blocks; returns how many.
int fill() {
    memory_arena_initialize_blocks(arena(), arena_bytes);
    int count = 0;
    while (count < 64 && memory_arena_allocate_block(arena(), 1000, &owners[count]) != nullptr)
        ++count;
    return count;
}

void packed_heap_answers_null_and_keeps_its_end() {
    const int count = fill();
    expect(count > 1, "the heap takes several blocks");
    expect(end_intact(), "full: the end marker is met");
    extra = nullptr;
    expect(memory_arena_allocate_block(arena(), 1000, &extra) == nullptr, "nothing reclaimable: no block");
    expect(end_intact(), "after the compaction: the end marker is still met");
}

void reclaimable_block_is_reused() {
    const int count = fill();
    memory_block_set_kind(owners[0], MEMORY_BLOCK_RECLAIMABLE);
    extra = nullptr;
    expect(count > 1 && memory_arena_allocate_block(arena(), 1000, &extra) != nullptr, "a reclaimed block is given");
    expect(end_intact(), "and the end marker is met");
}
} // namespace

// Freestanding: main is an ordinary function, so it needs C linkage to be the entry.
extern "C" int main() {
    packed_heap_answers_null_and_keeps_its_end();
    reclaimable_block_is_reused();
    if (failures == 0)
        puts("memory arena: all passed");
    return failures == 0 ? 0 : 1;
}
