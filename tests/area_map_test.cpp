// The map's floor plan, what can be seen on it (kf/platform/area_plan.h) and
// what was seen (kf/platform/map_seen.h).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <kf/platform/area_plan.h>
#include <kf/platform/map_seen.h>

#include <doctest/doctest.h>

#include <memory>
#include <string_view>
#include <vector>

using namespace kf;

namespace {
constexpr u8 nothing = 0xFF, floor_model = 3;

// A plan drawn as text from tile (10, 10) on, the first line the lowest z: '.' the lower
// layer, '^' the upper, ':' both, ' ' neither. The lower floors are at elevation 10, the upper at 40.
struct Drawn {
    std::unique_ptr<AreaPlan::Cells> cells = std::make_unique<AreaPlan::Cells>();
    AreaPlan plan;
    explicit Drawn(const std::vector<std::string_view> &rows) {
        cells->fill({nothing, 0});
        for (std::size_t z = 0; z < rows.size(); ++z)
            for (std::size_t x = 0; x < rows[z].size(); ++x) {
                const std::size_t tile = ((z + 10) * AreaPlan::side + x + 10) * 2;
                const char c = rows[z][x];
                if (c == '.' || c == ':')
                    cells->at(tile) = {floor_model, 10};
                if (c == '^' || c == ':')
                    cells->at(tile + 1) = {floor_model, 40};
            }
        plan.read(*cells);
    }
};
} // namespace

TEST_CASE("a plan knows its layers, their extent and whether it is one at all") {
    Drawn d({"...", ".:^", "  ^"});
    CHECK(d.plan.ready());
    CHECK_FALSE(d.plan.read(*d.cells)); // the same again
    CHECK(d.plan.drawn({10, 10}, 0));
    CHECK_FALSE(d.plan.drawn({12, 11}, 0));
    CHECK_FALSE(d.plan.drawn({-1, 0}, 0));
    CHECK_FALSE(d.plan.drawn({0, 80}, 1));
    const auto upper = d.plan.extent(1).value_or(AreaPlan::Box{});
    CHECK(upper.x0 == 11);
    CHECK(upper.x1 == 12);
    CHECK(upper.z1 == 12);
    CHECK(d.plan.layer_nearest({11, 11}, -10 * 128 - 50) == 0);
    CHECK(d.plan.layer_nearest({11, 11}, -40 * 128) == 1);
    CHECK_FALSE(d.plan.layer_nearest({30, 30}, 0));

    const auto cleared = std::make_unique<AreaPlan::Cells>(); // as the game leaves it between areas
    d.plan.read(*cleared);
    CHECK_FALSE(d.plan.ready());
}

TEST_CASE("a room is the rectangle its walls stop, not the corridor beyond") {
    const Drawn d({"....   ", "....   ", ".......", "....   ", ":      "});
    const auto room = d.plan.room_around({10, 10}, 0).value_or(AreaPlan::Room{});
    CHECK(room.x == doctest::Approx(12));
    CHECK(room.z == doctest::Approx(12));
    CHECK(room.short_side == 4);
    CHECK_FALSE(d.plan.room_around({40, 40}, 0));
}

TEST_CASE("sight stops at walls and shows them") {
    // A room, a wall, and a corridor behind it which the game's own window can light.
    const Drawn d({".....", ".....", "     ", ".....", ":    "});
    PlanSight sight;
    sight.cast(d.plan, {12, 10});
    CHECK(sight.sees({12, 10}, 0));
    CHECK(sight.sees({10, 11}, 0));
    CHECK(sight.sees({12, 12}, 0)); // the wall itself
    CHECK_FALSE(sight.sees({12, 13}, 0));
    CHECK_FALSE(sight.sees({10, 13}, 0));
    CHECK_FALSE(sight.sees({80, 13}, 0));
    CHECK(sight.sees({12, 11}, 0));
}

TEST_CASE("sight goes through a doorway, both ways the same") {
    const Drawn d({".......", ".......", "   .   ", ".......", ".......", ":      "});
    PlanSight from_door_side, from_far;
    from_door_side.cast(d.plan, {13, 10});
    CHECK(from_door_side.sees({13, 14}, 0));
    CHECK_FALSE(from_door_side.sees({10, 13}, 0));
    for (int x = 10; x < 17; ++x) {
        from_far.cast(d.plan, {x, 14});
        CHECK(from_far.sees({13, 10}, 0) == from_door_side.sees({x, 14}, 0));
    }
}

TEST_CASE("seen tiles are kept by slot and area, and come back from the file") {
    MapSeen seen;
    CHECK(seen.add({0, 2}, {5, 6}, 0));
    CHECK_FALSE(seen.add({0, 2}, {5, 6}, 0));
    CHECK_FALSE(seen.add({0, 2}, {80, 6}, 0));
    CHECK(seen.add({1, 2}, {7, 7}, 0));
    CHECK_FALSE(seen.has({1, 2}, {5, 6}, 0));
    CHECK(seen.take_unsaved(1)); // the new game was saved to slot 1
    CHECK_FALSE(seen.take_unsaved(1));
    CHECK(seen.has({1, 2}, {5, 6}, 0));
    CHECK(seen.has({1, 2}, {7, 7}, 0));
    CHECK_FALSE(seen.has({0, 2}, {5, 6}, 0));

    auto bytes = seen.file_bytes();
    CHECK(bytes.size() == 10 + 1602);
    const MapSeen back = MapSeen::from_file(bytes).value_or(MapSeen{});
    CHECK(back.has({1, 2}, {5, 6}, 0));
    CHECK_FALSE(back.has({1, 2}, {6, 6}, 0));
    bytes.pop_back();
    CHECK_FALSE(MapSeen::from_file(bytes));
    bytes.at(0) = std::byte{'X'};
    CHECK_FALSE(MapSeen::from_file(bytes));
    CHECK_FALSE(MapSeen::from_file({}));
}

TEST_CASE("a tile seen on one floor is not seen on the other, but in main's file it was") {
    MapSeen seen;
    seen.add({1, 2}, {5, 6}, 1);
    CHECK(seen.has({1, 2}, {5, 6}, 1));
    CHECK_FALSE(seen.has({1, 2}, {5, 6}, 0));

    std::vector<std::byte> old(10 + 802);
    for (std::size_t i = 0; const char c : std::string_view("KF2FOG\0\1\1", 9))
        old.at(i++) = static_cast<std::byte>(c);
    old.at(10) = std::byte{3};                     // slot 3, area 0
    old.at(12 + (6 * 80 + 5) / 8) = std::byte{32}; // tile (5, 6)
    const MapSeen read = MapSeen::from_file(old).value_or(MapSeen{});
    CHECK(read.has({3, 0}, {5, 6}, 0));
    CHECK(read.has({3, 0}, {5, 6}, 1));
    CHECK_FALSE(read.has({3, 0}, {4, 6}, 0));
}

TEST_CASE("a save state adds what its slot had seen and takes nothing away") {
    MapSeen then, now;
    then.add({3, 1}, {1, 1}, 0);
    then.add({2, 1}, {9, 9}, 0);
    now.add({3, 1}, {2, 2}, 0);
    CHECK(now.add_slot_bytes(3, then.slot_bytes(3)));
    CHECK(now.has({3, 1}, {1, 1}, 0));
    CHECK(now.has({3, 1}, {2, 2}, 0));
    CHECK_FALSE(now.has({3, 1}, {9, 9}, 0));
    const std::vector<std::byte> cut(100);
    CHECK_FALSE(now.add_slot_bytes(3, cut));
}
