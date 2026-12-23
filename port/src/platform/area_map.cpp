#include <kf/platform/area_map.h>

#include <kf/platform/game_bridge.h>
#include <kf/platform/game_hooks.h>
#include <kf/platform/host.h>
#include <kf/platform/map_seen.h>
#include <kf/platform/save_states.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

namespace kf {
namespace {
constexpr std::uint64_t ns_per_second = 1'000'000'000, write_every_ns = 10 * ns_per_second;
constexpr int last_slot = 9;
constexpr float eye_slack_tiles = 2; // a view from further off is a scene's, not the player's
constexpr int most_save_points = 16;

struct Spot {
    float x, z; // in tiles
};

struct State {
    AreaMapOptions options;
    std::filesystem::path file; // empty: kept for this run only
    MapSeen seen;
    bool unwritten = false;
    std::uint64_t written_ns = 0;

    AreaPlan plan;
    PlanSight sight;
    PlanTile sight_from{-1, -1};
    MapSeen::Place place{0, -1};
    MapSeen::Tiles in_view;
    int layer = 0;
    std::vector<SavePlace> saves;
    std::vector<MapMarker> markers;
    Spot before{}, now{}; // the player at the last two updates
    std::uint64_t before_ns = 0, now_ns = 0;
};
State state;

std::size_t bit_of(PlanTile tile, int layer) {
    return static_cast<std::size_t>(layer) * AreaPlan::tiles + static_cast<std::size_t>(tile.z) * AreaPlan::side +
           static_cast<std::size_t>(tile.x);
}
bool on_plan(PlanTile tile) { return tile.x >= 0 && tile.z >= 0 && tile.x < AreaPlan::side && tile.z < AreaPlan::side; }
float in_tiles(int world) { return static_cast<float>(world) / plan_tile_units; }

// ---- The file
// ---------------------------------------------------------------------------------------------------------
std::optional<std::vector<std::byte>> read_file(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        return std::nullopt;
    const std::vector<char> text{std::istreambuf_iterator<char>(in), {}};
    const auto bytes = std::as_bytes(std::span(text));
    return std::vector<std::byte>(bytes.begin(), bytes.end());
}

// Beside itself first, so a run cut short leaves the old file whole.
bool write_file(const std::filesystem::path &path, const std::vector<std::byte> &bytes) {
    std::filesystem::path part = path;
    part += ".tmp";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        for (const std::byte byte : bytes)
            out.put(static_cast<char>(byte));
        if (!out.flush())
            return false;
    }
    std::error_code error;
    std::filesystem::rename(part, path, error);
    return !error;
}

void write_seen() {
    if (!state.unwritten)
        return;
    state.unwritten = false;
    state.written_ns = host_clock_ns();
    if (!state.file.empty() && !write_file(state.file, state.seen.file_bytes()))
        std::fprintf(stderr, "kf2: map: %s could not be written\n", state.file.string().c_str());
}

// ---- Save states carry what their slot had seen
// -------------------------------------------------------------------------
std::vector<std::byte> capture() { return state.seen.slot_bytes(kf_game_death_reload_slot()); }

std::function<void()> read_state(std::span<const std::byte> bytes) {
    MapSeen checked;
    if (!checked.add_slot_bytes(0, bytes))
        return nullptr;
    return [kept = std::vector<std::byte>(bytes.begin(), bytes.end())] {
        state.unwritten = state.seen.add_slot_bytes(kf_game_death_reload_slot(), kept) || state.unwritten;
    };
}

// ---- One update
// ------------------------------------------------------------------------------------------------------- True when the
// plan is another than before.
bool read_plan() {
    const auto cells = std::make_unique<AreaPlan::Cells>();
    kf_game_map_cells(&cells->front().model);
    return state.plan.read(*cells);
}

void find_saves(bool plan_changed) {
    std::array<KfTalker, most_save_points> points{};
    const int count = kf_game_find_save_points(points.data(), most_save_points);
    std::vector<SavePlace> found;
    for (const KfTalker &point : std::span(points).first(static_cast<std::size_t>(count))) {
        const PlanTile tile{plan_tile_of(point.x), plan_tile_of(point.z)};
        const auto layer = state.plan.layer_nearest(tile, point.y);
        if (!layer)
            continue;
        const auto known = std::ranges::find_if(state.saves, [&](const SavePlace &save) {
            return save.tile.x == tile.x && save.tile.z == tile.z && save.layer == *layer;
        });
        if (!plan_changed && known != state.saves.end())
            found.push_back(*known);
        else if (const auto room = state.plan.room_around(tile, *layer))
            found.push_back({tile, *layer, *room});
    }
    state.saves = std::move(found);
}

void find_markers() {
    static const bool wanted = [] {
        const char *asked = std::getenv("KF_MAP_MARKERS");
        return asked && std::string_view(asked) == "1";
    }();
    state.markers.clear();
    if (!wanted)
        return;
    std::array<KfThing, KF_THING_CAPACITY> things{};
    for (int kind = 0; kind < KF_THING_KIND_COUNT; ++kind) {
        const int count = kf_game_find_things(static_cast<KfThingKind>(kind), things.data(), KF_THING_CAPACITY);
        const auto found = std::span(things).first(static_cast<std::size_t>(count));
        if (std::ranges::none_of(found, [](const KfThing &thing) { return thing.active != 0; }))
            continue; // none, or an area is loading
        for (const KfThing &thing : found) {
            const PlanTile tile{plan_tile_of(thing.x), plan_tile_of(thing.z)};
            if (!thing.drawn || !on_plan(tile))
                continue;
            if (const auto layer = state.plan.layer_nearest(tile, thing.y))
                state.markers.push_back({static_cast<MarkerKind>(kind), *layer, in_tiles(thing.x), in_tiles(thing.z)});
        }
    }
}

void note_player(const KfGamePlayer &player, bool same_area) {
    const Spot spot{in_tiles(player.x), in_tiles(player.z)};
    const bool walked = same_area && std::abs(spot.x - state.now.x) < 1 && std::abs(spot.z - state.now.z) < 1;
    state.before = walked ? state.now : spot;
    state.before_ns = state.now_ns;
    state.now = spot;
    state.now_ns = host_clock_ns();
}

void note_seen(const KfFarView &view, PlanTile player) {
    state.in_view.reset();
    bool any_new = false;
    const auto see = [&any_new](PlanTile tile, int layer) {
        state.in_view.set(bit_of(tile, layer));
        any_new = state.seen.add(state.place, tile, layer) || any_new;
    };
    const std::span masks(view.window, std::size_t{KF_VIEW_WINDOW_SIDE} * KF_VIEW_WINDOW_SIDE);
    for (int z = 0; z < KF_VIEW_WINDOW_SIDE; ++z)
        for (int x = 0; x < KF_VIEW_WINDOW_SIDE; ++x) {
            // Bits 0 and 1 are the layers shown; the others are the game's own marks.
            const unsigned shown =
                masks[static_cast<std::size_t>(z) * KF_VIEW_WINDOW_SIDE + static_cast<std::size_t>(x)];
            const PlanTile tile{view.window_x + x, view.window_z + z};
            for (int layer = 0; layer < AreaPlan::layers; ++layer)
                if ((shown >> layer & 1U) != 0 && on_plan(tile) && state.sight.sees(tile, layer))
                    see(tile, layer);
        }
    if (on_plan(player))
        see(player, state.layer);
    state.unwritten = state.unwritten || any_new;
}
} // namespace

void area_map_set_options(const AreaMapOptions &options) {
    if (options == state.options)
        return;
    const bool turned_off = state.options.enabled && !options.enabled;
    state.options = options;
    if (turned_off) {
        write_seen();
        state.place.region = -1;
    }
}

const AreaMapOptions &area_map_options() { return state.options; }

void area_map_start(const std::string &card_folder) {
    save_states_carry({"map.fog", capture, read_state});
    state.file = std::filesystem::path(card_folder) / "map.fog";
    const auto bytes = read_file(state.file);
    if (!bytes)
        return; // nothing seen yet
    if (auto seen = MapSeen::from_file(*bytes)) {
        state.seen = std::move(*seen);
        return;
    }
    std::fprintf(stderr, "kf2: map: %s is not a map's file: left alone, and this run's tiles are not kept\n",
                 state.file.string().c_str());
    state.file.clear();
}

void area_map_stop() { write_seen(); }

void area_map_world_viewed(const KfFarView &view) {
    if (!state.options.enabled)
        return;
    const KfGamePlayer player = kf_game_player();
    const int slot = kf_game_death_reload_slot();
    if (!player.in_area || slot < 0 || slot > last_slot)
        return;
    const bool plan_changed = read_plan();
    if (!state.plan.ready())
        return;
    if (state.place.slot == 0 && slot != 0)
        state.unwritten = state.seen.take_unsaved(slot) || state.unwritten;
    const bool same_area = state.place.region == player.region;
    if (!same_area)
        write_seen();
    state.place = {slot, player.region};
    state.layer = view.eye_layer == 1 ? 0 : 1;
    note_player(player, same_area);
    find_saves(plan_changed);
    find_markers();

    if (std::abs(view.eye_x - state.now.x) > eye_slack_tiles || std::abs(view.eye_z - state.now.z) > eye_slack_tiles)
        return;
    const PlanTile tile{plan_tile_of(player.x), plan_tile_of(player.z)};
    if (plan_changed || tile.x != state.sight_from.x || tile.z != state.sight_from.z) {
        state.sight.cast(state.plan, tile);
        state.sight_from = tile;
    }
    note_seen(view, tile);
    if (state.now_ns - state.written_ns >= write_every_ns)
        write_seen();
}

std::optional<AreaMapView> area_map_view() {
    const KfGamePlayer player = kf_game_player();
    if (!state.options.enabled || !player.in_area || player.region != state.place.region)
        return std::nullopt;
    // An update behind, so there is always a place to be going to.
    const std::uint64_t step_ns = state.now_ns - state.before_ns, since_ns = host_clock_ns() - state.now_ns;
    const float along = step_ns == 0 ? 1 : std::min(1.0f, static_cast<float>(since_ns) / static_cast<float>(step_ns));
    return AreaMapView{state.plan,
                       state.place.region,
                       state.layer,
                       {plan_tile_of(player.x), plan_tile_of(player.z)},
                       std::lerp(state.before.x, state.now.x, along),
                       std::lerp(state.before.z, state.now.z, along),
                       player.yaw,
                       state.saves,
                       state.markers};
}

TileSight area_map_sight(PlanTile tile, int layer) {
    if (!on_plan(tile))
        return TileSight::unseen;
    if (state.in_view.test(bit_of(tile, layer)))
        return TileSight::in_view;
    return !state.options.fill_in || state.seen.has(state.place, tile, layer) ? TileSight::remembered
                                                                              : TileSight::unseen;
}
} // namespace kf
