#include <verdite/quick_history.h>

namespace verdite {
namespace {

std::int64_t span_of(const QuickHistoryEntry &entry) {
    // Floor division, so a time before 1970 does not share span 0.
    const std::int64_t span = entry.time_s / quick_history_span_s;
    return entry.time_s < 0 && entry.time_s % quick_history_span_s != 0 ? span - 1 : span;
}

// Whether an entry newer than `index` is in the same span.
bool span_seen(std::span<const QuickHistoryEntry> entries, std::size_t index) {
    for (std::size_t i = 0; i < index; ++i)
        if (span_of(entries[i]) == span_of(entries[index]))
            return true;
    return false;
}

} // namespace

std::vector<bool> quick_history_keep(std::span<const QuickHistoryEntry> newest_first) {
    std::vector<bool> keep(newest_first.size(), false);
    std::size_t spans = 0, leaves = 0;
    for (std::size_t i = 0; i < newest_first.size(); ++i) {
        bool take = i < quick_history_newest;
        if (!span_seen(newest_first, i) && spans < quick_history_spans) {
            ++spans;
            take = true;
        }
        // The last on its map before a save on another (the entry just newer is elsewhere).
        if (i >= quick_history_newest && newest_first[i - 1].map != newest_first[i].map
            && leaves < quick_history_map_leaves) {
            ++leaves;
            take = true;
        }
        keep[i] = take;
    }
    return keep;
}

} // namespace verdite
