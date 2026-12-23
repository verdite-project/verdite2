// The display buffers' drawing lists (display_picture.h).
#include "display_picture.h"

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

using namespace kf;
using namespace kf::psx;

namespace {
constexpr TextureArea whole = {0, 0, 320, 240};
DrawFace face_at(float x) {
    DrawFace face{};
    face.vertices[0].x = x;
    return face;
}
} // namespace

TEST_CASE("a fill of all of it starts the list afresh, of a part draws over it") {
    DisplayPicture picture(0, 240);
    picture.draw(face_at(1));
    picture.fill({0, 0, 160, 240}, {255, 0, 0});
    CHECK(picture.faces().size() == 2);
    const auto version = picture.version();
    picture.fill(whole, {1, 2, 3});
    CHECK(picture.faces().empty());
    CHECK(picture.style().color == std::array<u8, 3>{1, 2, 3});
    CHECK(picture.version() != version);
}

TEST_CASE("its part of video memory is in its own pixels, and none elsewhere") {
    const DisplayPicture picture(0, 240);
    const auto part = picture.part_of({300, 200, 64, 64});
    const TextureArea cut = part.value_or(TextureArea{});
    CHECK(cut.x == 300);
    CHECK(cut.y == 0);
    CHECK(cut.width == 20);
    CHECK(cut.height == 24);
    CHECK_FALSE(picture.part_of({0, 0, 320, 240}));
    CHECK_FALSE(picture.part_of({320, 240, 64, 64}));
}

TEST_CASE("an upload is drawn from where it was written, in pages, over black") {
    DisplayPicture picture(0, 240);
    picture.upload(whole);
    const std::vector<DrawFace> faces = picture.faces();
    REQUIRE(faces.size() == 3);
    CHECK(faces[0].material.kind == SurfaceKind::Solid);
    CHECK(faces[1].material.source.y == 240);
    CHECK(faces[2].material.source.x == 256);
    CHECK(faces[2].vertices[0].x == 256);
    CHECK(faces[2].vertices[1].x == 320);
    CHECK(faces[2].material.source.format == TextureFormat::Direct16);
}

TEST_CASE("a movie's slices replace themselves instead of piling up") {
    DisplayPicture picture(0, 0);
    picture.fill(whole, {});
    for (int frame = 0; frame < 3; ++frame)
        for (int x = 0; x < 320; x += 16)
            picture.upload({x, 20, 16, 200});
    CHECK(picture.faces().size() == 20 * 2);
}

TEST_CASE("a movie's whole frame hides what was there, beside it too") {
    DisplayPicture picture(0, 0);
    picture.fill(whole, {255, 255, 255});
    picture.draw(face_at(340));
    for (int x = 0; x < 304; x += 16)
        picture.upload({x, 0, 16, 240});
    CHECK(picture.style().color == std::array<u8, 3>{255, 255, 255});
    picture.upload({304, 0, 16, 240});
    CHECK(picture.style().color == std::array<u8, 3>{});
    CHECK(picture.faces().size() == 20 * 2);
}

TEST_CASE("a kept picture is under what is drawn after it") {
    DisplayPicture picture(0, 0);
    picture.draw(face_at(1));
    picture.put_kept(3);
    picture.draw(face_at(2));
    CHECK(picture.style().kept == 3);
    CHECK(picture.faces().size() == 1);
}

TEST_CASE("640 columns are handed over as 320") {
    DisplayPicture picture(0, 0);
    picture.set_width(640);
    picture.draw(face_at(640));
    CHECK(picture.faces()[0].vertices[0].x == 320);
}
