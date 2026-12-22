#include <kf/platform/far_cells.h>

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

using namespace kf;

namespace {
// Looking along z from the middle of cell (40, 40); the game's window is lit as far as its cone goes.
constexpr ViewCone cone{40.5f, 40.5f, 0, 1, -0.5f, 10.5f, 1, 9};
constexpr u8 eye_layer = 1;
CellLayers open(int, int) { return {eye_layer, false}; }

struct GameWindow {
    std::array<u8, FarCells::window_side * FarCells::window_side> masks{};
    GameWindow() {
        for (int z = 40; z <= 50; ++z)
            for (int x = 40 - (z - 39); x <= 40 + (z - 39); ++x)
                if (x >= 28 && x < 52)
                    masks[static_cast<std::size_t>((z - 35) * FarCells::window_side + x - 28)] = eye_layer | FarCells::in_view;
    }
    FarCells::Window view() const { return {masks, 28, 35}; }
};
} // namespace

TEST_CASE("far cells: none for the game's own view") {
    FarCells far;
    far.find(cone, {}, GameWindow{}.view(), eye_layer, open);
    CHECK(far.shown().cells().empty());
}

TEST_CASE("far cells: a longer view adds cells past the game's, to the reach") {
    FarCells far;
    far.find(cone, {1, 15}, GameWindow{}.view(), eye_layer, open);
    CHECK(far.shown().mask_at(40, 50) == 0); // the game has it
    CHECK(far.shown().mask_at(40, 52) == eye_layer);
    CHECK(far.shown().mask_at(40, 55) == eye_layer);
    CHECK(far.shown().mask_at(40, 56) == 0);
    CHECK(far.shown().mask_at(40, 30) == 0); // behind
    CHECK(far.shown().mask_around(40, 58, 3) == eye_layer);
    CHECK(far.shown().mask_around(40, 60, 3) == 0);
    far.find(cone, {}, GameWindow{}.view(), eye_layer, open);
    CHECK(far.shown().mask_at(40, 52) == 0); // the last view's are gone
}

TEST_CASE("far cells: a wall stops them, and the game's dark cells stay dark") {
    FarCells far;
    far.find(cone, {1, 15}, GameWindow{}.view(), eye_layer,
             [](int, int z) { return CellLayers{z >= 52 ? u8{0} : eye_layer, false}; });
    CHECK(far.shown().mask_at(40, 54) == 0);
    GameWindow walled;
    for (u8 &mask : walled.masks)
        mask &= FarCells::in_view;
    far.find(cone, {1.5f, 15}, walled.view(), eye_layer, open);
    CHECK(far.shown().cells().empty());
}

TEST_CASE("far cells: an opening shows the other layer") {
    FarCells far;
    far.find(cone, {1, 15}, GameWindow{}.view(), eye_layer,
             [](int, int z) { return CellLayers{z >= 53 ? u8{3} : eye_layer, z == 52}; });
    CHECK(far.shown().mask_at(40, 52) == 3);
    CHECK(far.shown().mask_at(40, 54) == 3);
}

TEST_CASE("far cells: at the map's edge") {
    ViewCone edge = cone;
    edge.eye_x = edge.eye_z = 79.5f;
    std::array<u8, FarCells::window_side * FarCells::window_side> masks;
    masks.fill(eye_layer);
    FarCells far;
    far.find(edge, {1.5f, 15}, {masks, 70, 70}, eye_layer, open);
    for (const FarCell &cell : far.shown().cells())
        CHECK((cell.x < FarCells::map_side && cell.z < FarCells::map_side));
    CHECK(far.shown().mask_at(80, 80) == 0);
}

TEST_CASE("far cells: a view that turns has what is around it, apart from what it shows") {
    FarCells far;
    FarView view;
    view.turns = true;
    far.find(cone, view, GameWindow{}.view(), eye_layer, open);
    CHECK(far.shown().cells().empty());
    CHECK(far.turned().mask_at(40, 30) == eye_layer); // behind
    CHECK(far.turned().mask_at(40, 39) == (eye_layer | FarCells::near_clipped | FarCells::near_prepare));
    CHECK(far.turned().mask_at(40, 45) == 0); // the game has it
    CHECK(far.turned().mask_at(40, 28) == 0); // past the game's reach
    far.find(cone, {}, GameWindow{}.view(), eye_layer, open);
    CHECK(far.turned().cells().empty());
}

TEST_CASE("far cells: a wall hides what the view can turn to") {
    FarCells far;
    FarView view;
    view.turns = true;
    far.find(cone, view, GameWindow{}.view(), eye_layer,
             [](int, int z) { return CellLayers{z <= 38 ? u8{0} : eye_layer, false}; });
    CHECK(far.turned().mask_at(40, 39) != 0);
    CHECK(far.turned().mask_at(40, 36) == 0);
}

TEST_CASE("far cells: water shows what walls hide from the eye, ahead and on its layer") {
    GameWindow walled;
    constexpr std::size_t first_dark = std::size_t{45 - 35} * FarCells::window_side; // the row z = 45
    for (std::size_t i = first_dark; i < walled.masks.size(); ++i)
        walled.masks[i] &= FarCells::in_view;
    FarView view;
    view.mirror_slope = 0.5f;
    FarCells far;
    far.find(cone, view, walled.view(), eye_layer, open);
    CHECK(far.shown().cells().empty());
    CHECK(far.turned().mask_at(40, 47) == eye_layer);
    CHECK(far.turned().mask_at(40, 30) == 0); // behind
    CHECK(far.turned().mask_at(40, 44) == 0); // the game has it
    far.find(cone, view, walled.view(), eye_layer, [](int, int) { return CellLayers{2, false}; });
    CHECK(far.turned().cells().empty()); // the other layer's
}

TEST_CASE("far cells: a pitched view's water shows more to the sides, and all round when steep") {
    const float level = mirror_slope_for(0, 0.8f, 0.6f), down = mirror_slope_for(-0.5f, 0.8f, 0.6f);
    CHECK(level == doctest::Approx(0.8f));
    CHECK(down > level);
    CHECK(down == doctest::Approx(mirror_slope_for(0.5f, 0.8f, 0.6f)));
    FarView view;
    view.mirror_slope = mirror_slope_for(-0.95f, 0.8f, 0.6f);
    FarCells far;
    far.find(cone, view, GameWindow{}.view(), eye_layer, open);
    CHECK(far.turned().mask_at(40, 33) == eye_layer); // behind
}
