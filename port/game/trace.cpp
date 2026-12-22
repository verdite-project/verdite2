// GAME's half of the state trace (kf/platform/game_trace.h). Compiled into GAME
// like an original unit.
#include <kf/psx/libc.h>
#include <kf/platform/game_trace.h>

#pragma clang section bss = "kf_game_bss" data = "kf_game_data"
namespace kf_game {
#include <kf/game/actor.h>
#include <kf/game/effect.h>
#include <kf/game/event_counter.h>
#include <kf/game/event_state.h>
#include <kf/game/map_object.h>
#include <kf/game/player.h>

namespace trace {
template <typename T> void put(const KfTraceSink &sink, const T &field) {
    sink.append(sink.out, &field, sizeof field);
}

// The bytes of record from the field at first up to end, which hold no pointer.
template <typename Record> void put_span(const KfTraceSink &sink, const Record &record, unsigned first, unsigned end) {
    sink.append(sink.out, reinterpret_cast<const u8 *>(&record) + first, end - first);
}

// The fields from first to last of a record.
#define TRACE_RUN(sink, Record, record, first, last)                                                                   \
    trace::put_span(sink, record, __builtin_offsetof(Record, first),                                                   \
                    __builtin_offsetof(Record, last) + sizeof((record).last))

// A creature's target as its place in the region's target data; -1 for none.
int target_place(const Actor &actor) {
    if (actor.target == NULL)
        return -1;
    return static_cast<int>(reinterpret_cast<const u8 *>(actor.target) - actor_status.target_candidate_blob);
}
} // namespace trace
} // namespace kf_game

using namespace kf_game;

extern "C" void kf_game_trace_character(const KfTraceSink *sink) {
    const PlayerState &player = cur_avatar_status;
    TRACE_RUN(*sink, PlayerState, player, experience, equipment_effect_ticks);
    TRACE_RUN(*sink, PlayerState, player, weapon_attack_phase, weapon_guard_active);
    TRACE_RUN(*sink, PlayerState, player, equipped_head_id, turn_step_limit);
}

extern "C" void kf_game_trace_creatures(const KfTraceSink *sink) {
    for (const Actor &actor : actor_status.actors) {
        // Without the motion vector's pad word, which the game copies unset from its stack.
        TRACE_RUN(*sink, Actor, actor, slot_state, motion.vector.vz);
        trace::put(*sink, actor.turn_rate);
        trace::put(*sink, trace::target_place(actor));
        TRACE_RUN(*sink, Actor, actor, movement_yaw, action_tail);
    }
}

extern "C" void kf_game_trace_objects(const KfTraceSink *sink) {
    // The tail and the action scratch are unions that hold a pointer for some
    // actions; what they lead to shows in the fields here.
    for (const MapObject &object : map_objects_slots.objects)
        TRACE_RUN(*sink, MapObject, object, layer_mask, scale);
}

extern "C" void kf_game_trace_effects(const KfTraceSink *sink) {
    // The vectors' pad words are left out: the game copies them unset from its stack.
    for (const EffectRecord &effect : effect_status.records) {
        TRACE_RUN(*sink, EffectRecord, effect, type, lighting_blend_q12);
        trace::put(*sink, effect.animation_phase_q12);
        TRACE_RUN(*sink, EffectRecord, effect, position.vx, position.vz);
        TRACE_RUN(*sink, EffectRecord, effect, rotation.vx, rotation.vz);
        TRACE_RUN(*sink, EffectRecord, effect, scale_x, scale_z);
        trace::put(*sink, effect.scale_threshold);
        TRACE_RUN(*sink, EffectRecord, effect, direction.vx, direction.vz);
    }
}

extern "C" void kf_game_trace_events(const KfTraceSink *sink) {
    trace::put(*sink, event_item_counters_table);
    trace::put(*sink, cur_evt_state.control.bytes);
}

extern "C" void kf_game_trace_map(const KfTraceSink *sink) { trace::put(*sink, pl_ext_7540.map_cells); }
