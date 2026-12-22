#include "scene_recorder.h"

#include <kf/renderer/constants.h>

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <array>
#include <vector>

using namespace kf;
using namespace kf::psx;

namespace {
constexpr MATRIX identity = {{{4096, 0, 0}, {0, 4096, 0}, {0, 0, 4096}}, {}};

GeometryState state() {
    GeometryState out{};
    out.rotation = out.light = out.color = identity;
    out.depth_a = -100;
    return out;
}

CameraPose at_origin() {
    CameraPose out{};
    out.view = identity;
    return out;
}

ScenePoint point(float x, float y, float z, int cue = 0) {
    return {{x, y, z}, {x, y, z}, x * 200 / z + 160.25f, y * 200 / z + 120.5f, cue};
}

SceneRecorder recording() {
    SceneRecorder out;
    out.set_enabled(true);
    out.begin(at_origin());
    return out;
}

// A triangle 1000 ahead of the camera, as the game hands it over.
struct Drawn {
    std::array<SVECTOR, 3> posed{};
    std::array<int, 3> out{};
    std::array<const void *, 3> corners = {&out[0], &out[1], &out[2]};
    int packet = 0, color = 0;

    void draw(SceneRecorder &recorder, FogCurve curve = FogCurve::bent) {
        recorder.vertices(posed, curve, state());
        for (std::size_t i = 0; i < out.size(); ++i)
            recorder.projected(&out[i], posed[i], point(static_cast<float>(i) * 100, 50, 1000));
        recorder.lit(&color, {{0, 0, 4096}, {128, 128, 128}, {64, 64, 64}});
        recorder.face(&packet, corners, state());
    }
};

DrawFace packet_face() {
    DrawFace face{};
    face.shape = FaceShape::Triangle;
    face.material.kind = SurfaceKind::Texture;
    for (Vertex &corner : face.vertices)
        corner.x = corner.y = 7;
    return face;
}
} // namespace

TEST_CASE("scene: a packet's face gets its corners' place, light and fog") {
    SceneRecorder recorder = recording();
    recorder.drawing(DrawnSpace::world, {});
    Drawn drawn;
    drawn.draw(recorder);
    const SceneFace *scene = recorder.face_of(&drawn.packet);
    REQUIRE(scene);
    const SceneLight *light = recorder.light_of(&drawn.color);
    const std::array lights = {light, light, light};
    const DrawFace face = placed_face(packet_face(), *scene, lights, {true, true});
    CHECK(face.vertices[1].x == doctest::Approx(180.25));
    CHECK(face.vertices[1].w == 1000);
    CHECK(face.vertices[1].cx == 100);
    CHECK(face.vertices[1].clear_r == doctest::Approx(0.5));
    CHECK(face.vertices[1].nz == 4096);
    CHECK(face.light_set == 1);
    CHECK(face.fogged);
    CHECK(face.depth_tested);

    const DrawFace whole_pixels = placed_face(packet_face(), *scene, lights, {});
    CHECK(whole_pixels.vertices[1].x == 7);
    CHECK(whole_pixels.vertices[1].w == 0);

    const Scene finished = recorder.finish();
    CHECK(finished.camera.has_value());
    REQUIRE(finished.light_sets.size() == 1);
    CHECK(finished.light_sets[0].fog.curve == FogCurve::bent);
    CHECK(finished.light_sets[0].fog.slope == -100);
    CHECK_FALSE(recorder.face_of(&drawn.packet));
}

TEST_CASE("scene: a corner the library did not light leaves the face its own colours") {
    SceneRecorder recorder = recording();
    recorder.drawing(DrawnSpace::world, {});
    Drawn drawn;
    drawn.draw(recorder);
    const SceneFace *scene = recorder.face_of(&drawn.packet);
    REQUIRE(scene);
    const std::array<const SceneLight *, 3> lights{};
    const DrawFace face = placed_face(packet_face(), *scene, lights, {true, true});
    CHECK(face.light_set == 0);
    CHECK_FALSE(face.fogged);
}

TEST_CASE("scene: what moves with the view stays put, the sky is behind everything") {
    SceneRecorder recorder = recording();
    Drawn weapon, sky;
    weapon.draw(recorder);
    recorder.drawing(DrawnSpace::backdrop, {});
    sky.draw(recorder);
    const SceneFace *held = recorder.face_of(&weapon.packet), *behind = recorder.face_of(&sky.packet);
    REQUIRE(held);
    REQUIRE(behind);
    const DrawFace weapon_face = placed_face(packet_face(), *held, {}, {true, true});
    CHECK(weapon_face.vertices[0].cz == 0);
    CHECK(weapon_face.vertices[0].w == 1000);
    CHECK(weapon_face.part == 0);
    const DrawFace sky_face = placed_face(packet_face(), *behind, {}, {true, true});
    CHECK_FALSE(sky_face.depth_tested);
    CHECK(sky_face.part == 1);
    const Scene finished = recorder.finish();
    REQUIRE(finished.parts.size() == 1);
    CHECK(std::holds_alternative<Backdrop>(finished.parts[0]));
}

TEST_CASE("scene: what moves with the view goes from its place on the screen to the next") {
    SceneRecorder recorder = recording();
    GeometryState near = state();
    near.screen = 200;
    near.translation = {0, 0, 1000};
    const std::array<SVECTOR, 1> before = {{{100, 0, 0, 0}}}, after = {{{150, 0, 0, 0}}};
    const int out = 0, packet = 0;
    const std::array<const void *, 3> corners = {&out, &out, &out};
    const auto draw = [&](const std::array<SVECTOR, 1> &posed) {
        recorder.drawing(DrawnSpace::view, {7, 1});
        recorder.vertices(posed, FogCurve::none, near);
        recorder.projected(&out, posed[0], point(static_cast<float>(posed[0].vx), 0, 1000));
        recorder.face(&packet, corners, near);
    };
    draw(before);
    static_cast<void>(recorder.finish());
    recorder.begin(at_origin());
    draw(after);
    REQUIRE(recorder.face_of(&packet));
    CHECK(recorder.face_of(&packet)->back[0][0] == doctest::Approx(-10));
}

TEST_CASE("scene: a polygon the library cut is drawn whole, once, on the game's fog curve") {
    SceneRecorder recorder = recording();
    recorder.drawing(DrawnSpace::world, {});
    const std::array<SVECTOR, 4> posed{};
    recorder.vertices(posed, FogCurve::bent, state());
    const std::array<const SVECTOR *, 4> vertices = {&posed[0], &posed[1], &posed[2], &posed[3]};
    const std::array points = {point(0, 0, 1000), point(1, 0, 1000, 2048), point(0, 1, 1000, 3200), point(1, 1, 1000)};
    const std::array<std::array<float, 2>, 4> uvs = {{{0, 0}, {0.5f, 0}, {0, 0.5f}, {0.5f, 0.5f}}};
    recorder.clipped(vertices, points, uvs);
    const int shade = 0, first = 0, second = 0;
    recorder.lit(&shade, {{0, 0, 4096}, {128, 128, 128}, {128, 128, 128}});
    recorder.clipped_face(&first, &shade, state());
    recorder.clipped_rest(&second);
    const SceneFace *whole = recorder.face_of(&first), *rest = recorder.face_of(&second);
    REQUIRE(whole);
    REQUIRE(rest);
    CHECK(rest->hidden);
    CHECK_FALSE(whole->hidden);
    const DrawFace face = placed_face(packet_face(), *whole, {}, {true, true});
    CHECK(face.shape == FaceShape::Quad);
    CHECK(face.vertices[3].u == 0.5f);
    CHECK(face.vertices[0].r == doctest::Approx(1));
    CHECK(face.vertices[1].r == doctest::Approx(0.5));
    CHECK(face.vertices[2].r == doctest::Approx(0.0234).epsilon(0.01)); // 3200 + 2 x 400 of 4096
    CHECK(face.light_set == 1);
}

TEST_CASE("scene: points on the screen, and a recorder that is off, leave packets as they are") {
    SceneRecorder recorder = recording();
    Drawn drawn;
    drawn.draw(recorder);
    recorder.vertices_on_screen({}, {}, state()); // the same places, written without a projection
    const int hud = 0;
    recorder.face(&hud, drawn.corners, state());
    CHECK_FALSE(recorder.face_of(&hud));
    recorder.set_enabled(false);
    CHECK_FALSE(recorder.face_of(&drawn.packet));
    drawn.draw(recorder);
    CHECK_FALSE(recorder.face_of(&drawn.packet));
}

namespace {
// Three corners in camera space, projected; whole pixels are left to the game.
struct Corners {
    std::array<SVECTOR, 3> posed{};
    std::array<int, 3> out{};
    std::array<const void *, 3> at = {&out[0], &out[1], &out[2]};

    std::optional<bool> turned_away(SceneRecorder &recorder, const std::array<ScenePoint, 3> &points) {
        recorder.vertices(posed, FogCurve::bent, state());
        for (std::size_t i = 0; i < out.size(); ++i)
            recorder.projected(&out[i], posed[i], points[i]);
        return recorder.turned_away(at);
    }
};
} // namespace

TEST_CASE("scene: a face thinner than a pixel is judged by its true corners") {
    SceneRecorder recorder = recording();
    recorder.drawing(DrawnSpace::world, {});
    Corners corners;
    const std::array thin = {point(0, 0, 1000), point(1, 0, 1000), point(0, 100, 1000)};
    CHECK_FALSE(corners.turned_away(recorder, thin).has_value()); // whole pixels are to say
    recorder.judge_faces({true, false});
    CHECK(corners.turned_away(recorder, thin) == false);
    CHECK(corners.turned_away(recorder, {thin[0], thin[2], thin[1]}) == true);
    // One corner behind the eye: the wall beside it still faces it.
    CHECK(corners.turned_away(recorder, {point(-100, -50, 500), point(-100, -50, -500), point(-100, 50, 500)}) !=
          corners.turned_away(recorder, {point(100, -50, 500), point(100, -50, -500), point(100, 50, 500)}));
}

TEST_CASE("scene: a face seen from only one of two updates' places is kept, for one side") {
    SceneRecorder recorder = recording();
    recorder.judge_faces({true, true});
    static_cast<void>(recorder.finish());
    CameraPose moved = at_origin();
    moved.position.vx = 200;
    recorder.begin(moved);
    recorder.drawing(DrawnSpace::world, {});
    // A wall along the view, 100 to the left now: 100 to the right of where the eye was.
    Corners corners;
    const std::array wall = {point(-100, -50, 500), point(-100, -50, 900), point(-100, 50, 500)};
    CHECK(corners.turned_away(recorder, wall) == false);
    CHECK(corners.turned_away(recorder, {wall[0], wall[2], wall[1]}) == false);
    int packet = 0;
    recorder.face(&packet, corners.at, state());
    REQUIRE(recorder.face_of(&packet));
    CHECK(recorder.face_of(&packet)->one_sided);
}

TEST_CASE("scene: the HUD's models keep their fractions and are carried from the last update") {
    SceneRecorder recorder = recording();
    std::array<SVECTOR, 3> posed{};
    posed[1].vx = 10;
    std::array<int, 3> out{};
    int packet = 0;
    const auto draw = [&](double x) {
        GeometryState at = state();
        at.translation = {x, 20, 0};
        recorder.drawing(DrawnSpace::view, {7, 1});
        recorder.vertices_on_screen(posed, {out.data(), sizeof out[0]}, at);
        const std::array<const void *, 3> corners = {&out[0], &out[1], &out[2]};
        recorder.face(&packet, corners, at);
    };
    draw(30);
    static_cast<void>(recorder.finish());
    recorder.begin(at_origin());
    draw(34.5);
    const SceneFace *scene = recorder.face_of(&packet);
    REQUIRE(scene);
    const DrawFace face = placed_face(packet_face(), *scene, {}, {true, true});
    CHECK(face.vertices[1].x == doctest::Approx(44.5));
    CHECK(face.vertices[1].bx == doctest::Approx(-4.5));
    CHECK(face.vertices[1].w == 0);
    CHECK(face.vertices[1].cz == 0);
    CHECK(face.light_set == 0);
}

TEST_CASE("scene: a model is carried on from the picture before, but not across a fresh start") {
    SceneRecorder recorder = recording();
    const auto drawn_part = [&recorder] {
        Drawn drawn;
        recorder.drawing(DrawnSpace::world, {1, 7});
        drawn.draw(recorder);
        const SceneFace *face = recorder.face_of(&drawn.packet);
        const u16 part = face ? face->part : u16{0};
        static_cast<void>(recorder.finish());
        recorder.begin(at_origin());
        return part;
    };
    static_cast<void>(drawn_part());
    CHECK(drawn_part() != 0);
    recorder.start_afresh();
    recorder.begin(at_origin());
    CHECK(drawn_part() == 0);
    CHECK(drawn_part() != 0);
}
