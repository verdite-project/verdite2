// The quick save history's rule, with holyland's cases (tests/quick_history_test.c there).
#include <verdite/quick_history.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>

using namespace verdite;

namespace {

constexpr std::int64_t span = quick_history_span_s;

std::size_t kept(const std::vector<bool> &keep) {
    return static_cast<std::size_t>(std::ranges::count(keep, true));
}

// Adds one save and thins, as the game does: the list stays newest first.
void add_and_thin(std::vector<QuickHistoryEntry> &list, QuickHistoryEntry save) {
    list.insert(list.begin(), save);
    const auto keep = quick_history_keep(list);
    std::vector<QuickHistoryEntry> thinned;
    for (std::size_t i = 0; i < list.size(); ++i)
        if (keep[i])
            thinned.push_back(list[i]);
    list = std::move(thinned);
}

} // namespace

TEST_CASE("an empty history keeps nothing") {
    CHECK(quick_history_keep({}).empty());
}

TEST_CASE("the quick save pressed ten times: the newest three stay, older spans' saves too") {
    std::vector<QuickHistoryEntry> entries;
    entries.reserve(12);
    for (int i = 0; i < 10; ++i)
        entries.push_back({10 * span + 99 - i, 1});
    entries.push_back({9 * span + 300, 1});
    entries.push_back({8 * span + 300, 1});
    const auto keep = quick_history_keep(entries);
    CHECK(kept(keep) == 5);
    for (std::size_t i = 0; i < 10; ++i)
        CHECK(keep[i] == (i < 3));
    CHECK((keep[10] && keep[11]));
}

TEST_CASE("one save in each of twenty spans: the newest spans") {
    std::vector<QuickHistoryEntry> entries;
    entries.reserve(20);
    for (int i = 0; i < 20; ++i)
        entries.push_back({(20 - i) * span, 1});
    const auto keep = quick_history_keep(entries);
    CHECK(kept(keep) == quick_history_spans);
    for (std::size_t i = 0; i < 20; ++i)
        CHECK(keep[i] == (i < quick_history_spans));
}

TEST_CASE("the last save on a map before one on another is kept") {
    const std::array<int, 8> maps = {2, 2, 2, 2, 1, 1, 3, 3};
    const std::array<bool, 8> want = {true, true, true, false, true, false, true, false};
    std::vector<QuickHistoryEntry> entries;
    entries.reserve(maps.size());
    for (int i = 0; i < 8; ++i)
        entries.push_back({5 * span + 500 - i, maps[static_cast<std::size_t>(i)]});
    const auto keep = quick_history_keep(entries);
    CHECK(kept(keep) == 5);
    for (std::size_t i = 0; i < 8; ++i)
        CHECK(keep[i] == want[i]);
}

TEST_CASE("many map changes in one span: the newest few of them") {
    std::vector<QuickHistoryEntry> entries;
    entries.reserve(20);
    for (int i = 0; i < 20; ++i)
        entries.push_back({span + 500 - i, i % 2});
    const auto keep = quick_history_keep(entries);
    CHECK(kept(keep) == quick_history_newest + quick_history_map_leaves);
}

TEST_CASE("three hours, a save each 30 s, then the quick save pressed 30 times") {
    std::vector<QuickHistoryEntry> list;
    std::int64_t t = 30;
    for (; t <= std::int64_t{3} * 3600; t += 30) {
        add_and_thin(list, {t, static_cast<int>(t / 300)});
        CHECK(list.size() <= quick_history_max);
        CHECK(list.front().time_s == t);
        for (std::size_t i = 1; i < list.size() && t - list[i].time_s <= 3600; ++i)
            CHECK(list[i - 1].time_s - list[i].time_s <= 2 * span);
    }
    t -= 30;
    for (int i = 0; i < 30; ++i)
        add_and_thin(list, {t, static_cast<int>(t / 300)});
    CHECK(list.size() <= quick_history_max);
    CHECK(std::ranges::any_of(list, [t](const QuickHistoryEntry &e) { return t - e.time_s >= span; }));
}
