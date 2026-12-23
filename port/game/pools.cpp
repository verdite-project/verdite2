// How full GAME's fixed pools are (kf/platform/game_bridge.h). Compiled into GAME like an
// original unit.
#include <kf/psx/libc.h>
#include <kf/platform/game_bridge.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/actor.h>
#include <kf/game/audio.h>
#include <kf/game/cd.h>
#include <kf/game/effect.h>
#include <kf/game/graphics.h>
#include <kf/game/map_object.h>
#include <kf/game/memory.h>
#include <kf/lib/overlay.h>

namespace {
template <class Record, int count, class InUse> int count_used(const Record (&table)[count], InUse in_use) {
    int used = 0;
    for (const Record &record : table)
        used += in_use(record) ? 1 : 0;
    return used;
}

// The model heap's bytes that what is in view holds; the rest is free or can be taken back.
int models_in_view_bytes() {
    int used = 0;
    const MemoryBlock *block = GAME_RESOURCE_ARENA_BASE;
    while (block->kind != MEMORY_BLOCK_END) {
        const int bytes = static_cast<int>(block->size + sizeof(MemoryBlock));
        if (block->kind == MEMORY_BLOCK_OWNED || block->kind == MEMORY_BLOCK_PENDING)
            used += bytes;
        block = reinterpret_cast<const MemoryBlock *>(reinterpret_cast<const u8 *>(block) + bytes);
    }
    return used;
}

int sound_banks_in_view() {
    int used = 0;
    for (int i = 0; i < AUDIO_VAB_STREAM_POOL_COUNT; ++i) {
        const AudioVabStreamState state = sound_status.vab_stream_slots[i].state;
        used += state == AUDIO_VAB_STREAM_IN_USE || state == AUDIO_VAB_STREAM_LOADING ? 1 : 0;
    }
    return used;
}
} // namespace
} // namespace kf_game

using namespace kf_game;

extern "C" KfPools kf_game_pools(void) {
    const PrimitiveBuffer *const packets = scene_display_sys.display_state.primitive_buffer;
    KfPools pools{};
    pools.animations = {count_used(scene_display_sys.pool_records,
                                   [](const PoolRecord &record) { return record.state != ANIMATION_CACHE_FREE; }),
                        ANIMATION_CACHE_CAPACITY};
    pools.heap_bytes = {kf_psx_heap_used(), static_cast<int>(KF_GAME_HEAP_BYTES)};
    pools.model_bytes = {models_in_view_bytes(), GAME_RESOURCE_ARENA_CAPACITY};
    pools.sound_banks = {sound_banks_in_view(), AUDIO_VAB_STREAM_POOL_COUNT};
    pools.voices = {count_used(sound_status.voices.handles,
                               [](const AudioVoiceHandle &handle) { return handle.voice_id != AUDIO_VOICE_ID_NONE; }),
                    AUDIO_VOICE_HANDLE_COUNT};
    pools.effects = {count_used(effect_status.records,
                                [](const EffectRecord &effect) { return effect.type != EFFECT_SLOT_FREE; }),
                     EFFECT_CAPACITY};
    pools.disc_requests = {count_used(cdrom_ctl.state.requests,
                                      [](const CdRequest &request) { return request.kind != CD_REQUEST_IDLE; }),
                           CD_REQUEST_CAPACITY};
    if (packets)
        pools.packet_bytes = {static_cast<int>(packets->cursor - packets->start),
                              static_cast<int>(packets->end - packets->start)};
    return pools;
}
