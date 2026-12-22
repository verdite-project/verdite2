#ifndef KF_INTERFACE_MAP_DRAWING_H
#define KF_INTERFACE_MAP_DRAWING_H

// Draws the area's map (kf/platform/area_map.h) on a canvas as the game's own
// map item looks: a slate green board in a metal frame, its rooms outlined and
// not filled, main's native style. Up is z growing, so the map is the area seen
// from above. Sizes are in pixels.

#include <kf/platform/area_map.h>

#include <verdite/ui_canvas.h>

namespace kf {
struct MapPlacing {
    verdite::ui::Point corner; // where the plan's top left is: tile 0's left, the last z's top
    float cell_px;             // a tile's side
    // Where a place in tiles is drawn.
    verdite::ui::Point at(float x, float z) const {
        return {corner.x + x * cell_px, corner.y + (static_cast<float>(AreaPlan::side) - z) * cell_px};
    }
};
// The scale and place that show a box of tiles whole in the area, a tile of air
// around it, no tile larger than most_cell_px.
MapPlacing map_fitted(const AreaPlan::Box &box, verdite::ui::Area into, float most_cell_px);

// The board's own colours.
verdite::ui::Colour map_text_colour();
verdite::ui::Colour map_dim_text_colour();

// The board without a plan, its frame inside its edge, and what the frame leaves.
void draw_map_board(verdite::ui::Canvas &canvas, verdite::ui::Area board);
void draw_map_frame(verdite::ui::Canvas &canvas, verdite::ui::Area board);
verdite::ui::Area map_inside_frame(verdite::ui::Area board);

// The rooms of the player's layer, the save points on it and the player, cut to the area.
void draw_map_plan(verdite::ui::Canvas &canvas, const AreaMapView &view, const MapPlacing &placing,
                   verdite::ui::Area inside);
} // namespace kf

#endif // KF_INTERFACE_MAP_DRAWING_H
