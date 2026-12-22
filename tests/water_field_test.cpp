#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "water_field.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace kf::psx;

namespace {
constexpr int side = 2048;
// Level tiles from (0, 0) to (across, across), a quad each.
std::vector<MapFace> tiles(int across) {
    std::vector<MapFace> out;
    for (int z = 0; z < across; ++z)
        for (int x = 0; x < across; ++x) {
            const int left = x * side, right = left + side, near = z * side, far = near + side;
            out.push_back({{{{left, 0, near}, {right, 0, near}, {left, 0, far}, {right, 0, far}}}, 4, true});
        }
    return out;
}

WaterField field_of(const std::vector<MapFace> &faces) {
    WaterField field;
    field.build([&](const WaterField::Visitor &visit) { std::ranges::for_each(faces, visit); });
    return field;
}

float most_rise(const WaterField &field, const WorldPlace &place) {
    float most = 0;
    for (int i = 0; i < 100; ++i)
        most = std::max(most, std::abs(field.rise(place, i * 0.1)));
    return most;
}
} // namespace

TEST_CASE("water: corners with water all round swell, the rim stays") {
    const WaterField field = field_of(tiles(3));
    CHECK(most_rise(field, {side, 0, side}) > 100);
    CHECK(most_rise(field, {side, 0, side}) <= 338);
    CHECK(most_rise(field, {0, 0, side}) == 0);
    CHECK(most_rise(field, {3 * side, 0, 3 * side}) == 0);
    CHECK(most_rise(field, {side, -128, side}) == 0); // no water at this height
}

TEST_CASE("water: a corner something else has too stays") {
    std::vector<MapFace> faces = tiles(3);
    faces.push_back({{{{side, 0, side}, {side, -side, side}, {side + 100, 0, side}}}, 3, false});
    const WaterField field = field_of(faces);
    CHECK(most_rise(field, {side, 0, side}) == 0);
    CHECK(most_rise(field, {2 * side, 0, side}) > 100);
}

TEST_CASE("water: the middle of a line goes with its ends, so near and far tiles meet") {
    const WaterField field = field_of(tiles(3));
    const auto rise = [&](int x, int z) { return field.rise({x, 0, z}, 1.3); };
    CHECK(rise(side + side / 2, side) == doctest::Approx((rise(side, side) + rise(2 * side, side)) / 2));
    CHECK(rise(side / 2, side) == doctest::Approx(rise(side, side) / 2)); // one end on the rim
    CHECK(rise(side + side / 2, side + side / 2) == doctest::Approx((rise(side, side) + rise(2 * side, 2 * side)) / 2));
}

TEST_CASE("water: a middle between whole places is found by either") {
    std::vector<MapFace> faces = tiles(3);
    for (MapFace &face : faces)
        for (WorldPlace &corner : face.corners)
            if (corner[0] == side)
                corner[0] += 1;
    const WaterField field = field_of(faces);
    CHECK(field.rise({side + side / 2, 0, side}, 1.3) != 0);
    CHECK(field.rise({side + side / 2, 0, side}, 1.3) == field.rise({side + side / 2 + 1, 0, side}, 1.3));
}

TEST_CASE("water: a map without any has no swell") {
    std::vector<MapFace> faces = tiles(3);
    for (MapFace &face : faces)
        face.water = false;
    CHECK(field_of(faces).swelling() == 0);
}
