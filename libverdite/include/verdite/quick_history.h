#ifndef VERDITE_QUICK_HISTORY_H
#define VERDITE_QUICK_HISTORY_H
// The quick save history's rule: which of the earlier quick saves to keep, so that one taken at a
// bad moment (HP low, poisoned, falling) never leaves the player with no way back, and pressing
// the quick save again and again replaces only the newest few. Holyland's rule
// (port/include/port/quick_history.h there). It keeps:
//   - the newest quick_history_newest, however close together;
//   - the newest save of each span of quick_history_span_s, for the last quick_history_spans spans
//     that have one;
//   - the last save on a map before a save on another, for the last quick_history_map_leaves of
//     those older than the newest.
// The spans are fixed stretches of time (0 to 10 minutes, 10 to 20, ...), not gaps between saves,
// so a span keeps its newest save until it is no longer among the last few. Game-agnostic: the
// game says when each save was taken and on which map.
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace verdite {

inline constexpr std::size_t quick_history_newest = 3;
inline constexpr std::int64_t quick_history_span_s = 600;
inline constexpr std::size_t quick_history_spans = 6;
inline constexpr std::size_t quick_history_map_leaves = 4;
inline constexpr std::size_t quick_history_max = quick_history_newest + quick_history_spans + quick_history_map_leaves;

struct QuickHistoryEntry {
    std::int64_t time_s = 0;   // when it was taken; the game's choice of clock
    int map = 0;               // where it was taken
};

// Which entries, given newest first, the history keeps: one flag each. At most quick_history_max.
std::vector<bool> quick_history_keep(std::span<const QuickHistoryEntry> newest_first);

} // namespace verdite

#endif // VERDITE_QUICK_HISTORY_H
