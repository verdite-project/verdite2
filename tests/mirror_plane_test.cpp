#include "mirror_plane.h"

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <array>

using namespace kf;
using namespace kf::psx;

namespace {
// A square of water on the picture, side pixels across.
DrawFace square(float side) {
    DrawFace face{};
    face.shape = FaceShape::Quad;
    for (std::size_t i = 0; i < 4; ++i) {
        face.vertices[i].x = (i & 1) != 0 ? side : 0;
        face.vertices[i].y = (i & 2) != 0 ? side : 0;
    }
    return face;
}
std::array<float, 4> level(float height) { return {height, height, height, height}; }
} // namespace

TEST_CASE("mirror plane: none without water, and none once it has left the picture") {
    MirrorPlane plane;
    CHECK_FALSE(plane.choose().has_value());
    plane.add(square(50), level(-1000));
    CHECK(plane.choose().value_or(0) == -1000);
    CHECK(plane.height().value_or(0) == -1000);
    CHECK_FALSE(plane.choose().has_value());
    CHECK_FALSE(plane.height().has_value());
}

TEST_CASE("mirror plane: the water that takes up most of the picture") {
    MirrorPlane plane;
    plane.add(square(40), level(-1000));
    plane.add(square(100), level(500));
    CHECK(plane.choose().value_or(0) == 500);
}

TEST_CASE("mirror plane: the last one stays while it has a fair share") {
    MirrorPlane plane;
    plane.add(square(50), level(-1000));
    plane.choose();
    plane.add(square(50), level(-1000));
    plane.add(square(60), level(500)); // 2500 of 3600
    CHECK(plane.choose().value_or(0) == -1000);
    plane.add(square(40), level(-1000));
    plane.add(square(60), level(500)); // 1600 of 3600
    CHECK(plane.choose().value_or(0) == 500);
}

TEST_CASE("mirror plane: not a waterfall, nor water beside the picture") {
    MirrorPlane plane;
    plane.add(square(100), std::array<float, 4>{0, 0, 300, 300});
    DrawFace beside = square(50);
    for (Vertex &corner : beside.vertices)
        corner.x += 2000;
    plane.add(beside, level(500));
    CHECK_FALSE(plane.choose().has_value());
}
