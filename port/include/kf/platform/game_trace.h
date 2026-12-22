#ifndef KF_PLATFORM_GAME_TRACE_H
#define KF_PLATFORM_GAME_TRACE_H

// GAME's state as bytes to compare between two runs, served by
// port/game/trace.cpp, which is compiled inside GAME. Pointers are left out or
// written as table indices, so traces of a 32-bit and a 64-bit build compare.
// Game thread only.

#ifdef __cplusplus
extern "C" {
#endif

// Where the bytes go: append is called with out for each run of them.
struct KfTraceSink {
    void *out;
    void (*append)(void *out, const void *bytes, unsigned size);
};

void kf_game_trace_character(const struct KfTraceSink *sink); // the player: stats, equipment, motion, timers
void kf_game_trace_creatures(const struct KfTraceSink *sink);
void kf_game_trace_objects(const struct KfTraceSink *sink); // map objects
void kf_game_trace_effects(const struct KfTraceSink *sink);
void kf_game_trace_events(const struct KfTraceSink *sink); // held items and script control
void kf_game_trace_map(const struct KfTraceSink *sink);    // the 80x80 cells

#ifdef __cplusplus
}
#endif

#endif // KF_PLATFORM_GAME_TRACE_H
