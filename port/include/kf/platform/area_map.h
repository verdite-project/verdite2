#ifndef KF_PLATFORM_AREA_MAP_H
#define KF_PLATFORM_AREA_MAP_H

// The map of the area, main's map mod built in: what the map windows
// (port/src/interface/map_window.h) draw. While map.enabled is on, each of
// GAME's updates notes which tiles the player has seen, whether or not a map is
// open; the tiles are kept in map.fog beside the memory card, and in save
// states. Nothing is written to the game. Game thread.

#include <kf/platform/area_plan.h>

#include <optional>
#include <span>
#include <string>

struct KfFarView; // kf/platform/game_hooks.h

namespace kf {
struct AreaMapOptions {
    bool enabled = false;                  // map.enabled
    bool fill_in = true;                   // map.fill_in: only what was seen is drawn, not the whole area
    std::string pad_button = "rightstick"; // map.pad_button: SDL's name for the button that opens the map, or ""
    bool operator==(const AreaMapOptions &) const = default;
};
void area_map_set_options(const AreaMapOptions &options);
const AreaMapOptions &area_map_options();
void area_map_start(const std::string &card_folder); // reads the tiles seen before
void area_map_stop();                                // writes those not yet written

// The game has found which tiles its view shows: once each time it draws the world.
void area_map_world_viewed(const KfFarView &view);

struct SavePlace {
    PlanTile tile;
    int layer;
    AreaPlan::Room room; // it is in
};
// What stands in the area, drawn only with KF_MAP_MARKERS=1 (for testing, as on main).
enum class MarkerKind : unsigned char { creature, object, effect, picture };
struct MapMarker {
    MarkerKind kind;
    int layer;
    float x, z; // in tiles
};
struct AreaMapView {
    const AreaPlan &plan;
    int region;
    int layer;       // the player's
    PlanTile player; // the tile they stand on
    float x, z;      // where they are, in tiles, moving smoothly between the game's updates
    int yaw;         // 4096 a turn, growing to the left; 0 faces z up
    std::span<const SavePlace> saves;
    std::span<const MapMarker> markers;
};
// Valid until the game's next update; nothing while no area is running.
std::optional<AreaMapView> area_map_view();

enum class TileSight : unsigned char { unseen, remembered, in_view };
// Of one layer of a tile of the running area; with fill_in off no tile is unseen.
TileSight area_map_sight(PlanTile tile, int layer);
} // namespace kf

#endif // KF_PLATFORM_AREA_MAP_H
