#include "map_drawing.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace kf {
namespace {
using verdite::ui::Area;
using verdite::ui::Canvas;
using verdite::ui::Colour;
using verdite::ui::Fill;
using verdite::ui::Point;

// Taken by main off a picture of the game's map item.
constexpr Colour field{0.227f, 0.322f, 0.227f, 1}, ink{0.055f, 0.125f, 0.055f, 1},
    other_layer{0.176f, 0.227f, 0.176f, 1};
constexpr Colour in_view{0.82f, 0.90f, 0.70f, 0.10f};
constexpr Colour frame_dark{0.259f, 0.259f, 0.227f, 1}, frame_light{0.482f, 0.549f, 0.498f, 1},
    frame_inner{0.314f, 0.314f, 0.314f, 1};
constexpr Colour pointer_body{0.906f, 0.769f, 0.773f, 1}, pointer_core{0.969f, 0.510f, 0.447f, 1};
constexpr Colour save_letter{1, 1, 1, 1}, save_edge{0.055f, 0.125f, 0.055f, 0.9f}, save_mark{0.72f, 0.78f, 0.62f, 1};

// By MarkerKind, main's.
constexpr std::array<Colour, 4> marker_colours = {
    {{0.87f, 0.38f, 0.32f, 1}, {0.72f, 0.78f, 0.62f, 1}, {0.70f, 0.62f, 0.82f, 1}, {0.85f, 0.72f, 0.42f, 1}}};

float frame_band(Area board) { return std::max(2.0f, std::min(board.width, board.height) * 0.022f); }

Area inset(Area area, float by) { return {area.x + by, area.y + by, area.width - 2 * by, area.height - 2 * by}; }

// The tiles that fall in the area.
AreaPlan::Box tiles_in(const MapPlacing &placing, Area area) {
    const auto tile = [&placing](float px, float corner) {
        return static_cast<int>(std::floor((px - corner) / placing.cell_px));
    };
    const auto held = [](int at) { return std::clamp(at, 0, AreaPlan::side - 1); };
    const int top = tile(area.y, placing.corner.y), bottom = tile(area.y + area.height, placing.corner.y);
    return {held(tile(area.x, placing.corner.x)), held(AreaPlan::side - 1 - bottom),
            held(tile(area.x + area.width, placing.corner.x)), held(AreaPlan::side - 1 - top)};
}

struct Plan {
    const AreaMapView &view;
    bool here(PlanTile tile) const {
        return view.plan.drawn(tile, view.layer) && area_map_sight(tile, view.layer) != TileSight::unseen;
    }
    // Only the layer the player is not on has something there.
    bool other_only(PlanTile tile) const {
        return !view.plan.drawn(tile, view.layer) && view.plan.drawn(tile, 1 - view.layer) &&
               area_map_sight(tile, 1 - view.layer) != TileSight::unseen;
    }
    bool lit(PlanTile tile) const {
        return view.plan.drawn(tile, view.layer) && area_map_sight(tile, view.layer) == TileSight::in_view;
    }
};

// Calls run(first, last) for each unbroken run of positions the test holds at.
template <class Test, class Run> void each_run(int first, int last, Test test, Run run) {
    int start = first;
    for (int at = first; at <= last + 1; ++at) {
        if (at <= last && test(at))
            continue;
        if (at > start)
            run(start, at - 1);
        start = at + 1;
    }
}

void fill_tiles(Canvas &canvas, const Plan &plan, const MapPlacing &placing, const AreaPlan::Box &box) {
    for (int z = box.z0; z <= box.z1; ++z) {
        const auto fill = [&](Colour colour) {
            return [&, colour](int x0, int x1) {
                const Point at = placing.at(static_cast<float>(x0), static_cast<float>(z + 1));
                canvas.rect({at.x, at.y, static_cast<float>(x1 - x0 + 1) * placing.cell_px, placing.cell_px}, colour,
                            Fill::Solid);
            };
        };
        each_run(box.x0, box.x1, [&](int x) { return plan.other_only({x, z}); }, fill(other_layer));
        each_run(box.x0, box.x1, [&](int x) { return plan.lit({x, z}); }, fill(in_view));
    }
}

// A line wherever a tile of the plan has none beside it: the walls, and the edge of what was seen.
void ink_walls(Canvas &canvas, const Plan &plan, const MapPlacing &placing, const AreaPlan::Box &box) {
    const float thick = std::max(1.0f, placing.cell_px * 0.17f);
    for (int z = box.z0 - 1; z <= box.z1; ++z)
        each_run(
            box.x0, box.x1, [&](int x) { return plan.here({x, z}) != plan.here({x, z + 1}); },
            [&](int x0, int x1) {
                const Point at = placing.at(static_cast<float>(x0), static_cast<float>(z + 1));
                canvas.rect({at.x - thick / 2, at.y - thick / 2,
                             static_cast<float>(x1 - x0 + 1) * placing.cell_px + thick, thick},
                            ink, Fill::Solid);
            });
    for (int x = box.x0 - 1; x <= box.x1; ++x)
        each_run(
            box.z0, box.z1, [&](int z) { return plan.here({x, z}) != plan.here({x + 1, z}); },
            [&](int z0, int z1) {
                const Point at = placing.at(static_cast<float>(x + 1), static_cast<float>(z1 + 1));
                canvas.rect({at.x - thick / 2, at.y - thick / 2, thick,
                             static_cast<float>(z1 - z0 + 1) * placing.cell_px + thick},
                            ink, Fill::Solid);
            });
}

void draw_save(Canvas &canvas, const SavePlace &save, const MapPlacing &placing) {
    constexpr float least_letter_px = 15, least_cell_px = 3;
    if (placing.cell_px < least_cell_px) { // too small for a letter
        const float half = std::clamp(placing.cell_px * 0.35f, 2.5f, 7.0f) * 0.8f;
        const Point at = placing.at(static_cast<float>(save.tile.x) + 0.5f, static_cast<float>(save.tile.z) + 0.5f);
        const Area mark{at.x - half, at.y - half, 2 * half, 2 * half};
        canvas.rect(mark, save_mark, Fill::Solid);
        canvas.rect(mark, ink, Fill::Outline);
        return;
    }
    // The place to save is the room, and the letter is as large as the room has space for.
    const float tiles = std::clamp(static_cast<float>(save.room.short_side) * 0.55f, 2.0f, 3.4f);
    const float size = std::max(placing.cell_px * tiles, least_letter_px), edge = std::max(1.0f, size / 12);
    const Point covers = canvas.text_size("S", size), centre = placing.at(save.room.x, save.room.z);
    const Point at{centre.x - covers.x / 2, centre.y - covers.y / 2};
    for (const Point side : {Point{-edge, 0}, Point{edge, 0}, Point{0, -edge}, Point{0, edge}})
        canvas.text({at.x + side.x, at.y + side.y}, "S", save_edge, size);
    canvas.text(at, "S", save_letter, size);
}

void draw_saves(Canvas &canvas, const AreaMapView &view, const MapPlacing &placing) {
    std::vector<AreaPlan::Room> lettered;
    for (const SavePlace &save : view.saves) {
        const auto same_room = [&save](const AreaPlan::Room &room) {
            return room.x == save.room.x && room.z == save.room.z;
        };
        if (save.layer != view.layer || area_map_sight(save.tile, save.layer) == TileSight::unseen ||
            std::ranges::any_of(lettered, same_room))
            continue;
        lettered.push_back(save.room);
        draw_save(canvas, save, placing);
    }
}

// What moves shows only where the player sees now; what stands, wherever it was seen.
// A map that does not fill in shows both.
bool marker_seen(const MapMarker &marker) {
    const TileSight sight =
        area_map_sight({static_cast<int>(marker.x), static_cast<int>(marker.z)}, marker.layer);
    const bool stands = marker.kind == MarkerKind::object || marker.kind == MarkerKind::picture;
    return stands || !area_map_options().fill_in ? sight != TileSight::unseen : sight == TileSight::in_view;
}

// A shape for each kind as well as a colour: on the small map they are a few pixels.
void draw_markers(Canvas &canvas, const AreaMapView &view, const MapPlacing &placing) {
    const float size = std::clamp(placing.cell_px * 0.35f, 2.5f, 7.0f);
    for (const MapMarker &marker : view.markers) {
        if (marker.layer != view.layer || !marker_seen(marker))
            continue;
        const Point at = placing.at(marker.x, marker.z);
        const Colour colour = marker_colours.at(static_cast<std::size_t>(marker.kind));
        const float square = size * 0.8f, reach = size * 0.9f;
        const std::array<Point, 3> triangle = {{{at.x, at.y - size},
                                                {at.x + size * 0.85f, at.y + size * 0.75f},
                                                {at.x - size * 0.85f, at.y + size * 0.75f}}};
        const std::array<Point, 4> diamond = {
            {{at.x, at.y - reach}, {at.x + reach, at.y}, {at.x, at.y + reach}, {at.x - reach, at.y}}};
        const Area box{at.x - square, at.y - square, 2 * square, 2 * square};
        switch (marker.kind) {
        case MarkerKind::creature:
            canvas.polygon(triangle, colour, Fill::Solid);
            canvas.polygon(triangle, ink, Fill::Outline);
            break;
        case MarkerKind::object:
            canvas.rect(box, colour, Fill::Solid);
            canvas.rect(box, ink, Fill::Outline);
            break;
        case MarkerKind::effect: canvas.polygon(diamond, colour, Fill::Solid); break;
        case MarkerKind::picture: canvas.circle(at, std::max(1.5f, size * 0.55f), colour, Fill::Solid); break;
        }
    }
}

// The marker of the game's own map: a blade with a crossbar and a boss, and a
// stepped point, in the middle of the player's tile and turned to the nearest
// quarter. Its parts are shares of its length, across it and along it.
struct PointerPart {
    float back, front, left, right;
};
void draw_player(Canvas &canvas, const AreaMapView &view, const MapPlacing &placing) {
    const float length = std::max(11.0f, placing.cell_px * 2.8f), blade = std::max(1.5f, length * 0.079f);
    const float thin = blade / 2 / length;
    const std::array<PointerPart, 6> outline = {{{-0.45f, 0.53f, -thin, thin},
                                                 {-thin, thin, -0.206f, 0.206f},
                                                 {0.294f, 0.357f, -0.206f, 0.206f},
                                                 {0.294f, 0.437f, -0.127f, 0.127f},
                                                 {-0.127f, 0.127f, -0.127f, 0.127f},
                                                 {-0.215f, 0.215f, -thin, thin}}};
    constexpr int turn = 4096, quarter = turn / 4;
    const int facing = ((view.yaw + quarter / 2) & (turn - 1)) / quarter; // 0 up, then to the left
    constexpr std::array<Point, 4> ahead = {{{0, -1}, {-1, 0}, {0, 1}, {1, 0}}};
    const Point forward = ahead.at(static_cast<std::size_t>(facing)), right{-forward.y, forward.x};
    const Point centre = placing.at(static_cast<float>(view.player.x) + 0.5f, static_cast<float>(view.player.z) + 0.5f);
    const auto part = [&](const PointerPart &p, float grown_px, Colour colour) {
        const auto at = [&](float along, float across) {
            return Point{centre.x + (forward.x * along + right.x * across) * length,
                         centre.y + (forward.y * along + right.y * across) * length};
        };
        const Point a = at(p.back, p.left), b = at(p.front, p.right);
        canvas.rect(
            inset({std::min(a.x, b.x), std::min(a.y, b.y), std::abs(a.x - b.x), std::abs(a.y - b.y)}, -grown_px),
            colour, Fill::Solid);
    };
    for (const PointerPart &p : outline)
        part(p, blade * 0.35f, ink);
    for (const PointerPart &p : outline)
        part(p, 0, pointer_body);
    part(outline[4], 0, pointer_core);
    part(outline[5], 0, pointer_core);
    part({-0.032f, 0.032f, -0.032f, 0.032f}, 0, pointer_body);
}
} // namespace

MapPlacing map_fitted(const AreaPlan::Box &box, Area into, float most_cell_px) {
    const float wide = static_cast<float>(box.x1 - box.x0 + 3), tall = static_cast<float>(box.z1 - box.z0 + 3);
    const float cell = std::clamp(std::min(into.width / wide, into.height / tall), 1.0f, std::max(1.0f, most_cell_px));
    const float middle_x = static_cast<float>(box.x0 + box.x1 + 1) / 2;
    const float middle_row = static_cast<float>(AreaPlan::side) - static_cast<float>(box.z0 + box.z1 + 1) / 2;
    return {{into.x + into.width / 2 - middle_x * cell, into.y + into.height / 2 - middle_row * cell}, cell};
}

Colour map_text_colour() { return {0.78f, 0.84f, 0.74f, 1}; }
Colour map_dim_text_colour() { return {0.60f, 0.68f, 0.58f, 1}; }

void draw_map_board(Canvas &canvas, Area board) { canvas.rect(board, field, Fill::Solid); }

void draw_map_frame(Canvas &canvas, Area board) {
    const float band = frame_band(board);
    canvas.rect(board, frame_dark, Fill::Outline, band);
    canvas.rect(inset(board, band * 0.8f), frame_light, Fill::Outline, band * 0.9f);
    canvas.rect(inset(board, band * 1.65f), frame_inner, Fill::Outline, std::max(1.0f, band * 0.3f));
}

Area map_inside_frame(Area board) { return inset(board, frame_band(board) * 2.2f); }

void draw_map_plan(Canvas &canvas, const AreaMapView &view, const MapPlacing &placing, Area inside) {
    const Plan plan{view};
    const AreaPlan::Box box = tiles_in(placing, inside);
    canvas.push_clip(inside);
    fill_tiles(canvas, plan, placing, box);
    ink_walls(canvas, plan, placing, box);
    draw_markers(canvas, view, placing);
    draw_saves(canvas, view, placing);
    draw_player(canvas, view, placing);
    canvas.pop_clip();
}
} // namespace kf
