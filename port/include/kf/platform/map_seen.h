#ifndef KF_PLATFORM_MAP_SEEN_H
#define KF_PLATFORM_MAP_SEEN_H

// The tiles the player has seen, on each layer, for each memory card slot and
// area: main's fog of war. main kept one mark for both layers of a tile, which
// drew rooms seen from the other floor; its file is still read. A game not yet
// saved or loaded has slot 0; what it saw goes to the slot it is first saved
// to. No game or host calls, so it tests on its own.

#include <kf/platform/area_plan.h>

#include <bitset>
#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <vector>

namespace kf {
class MapSeen {
public:
    using Tiles = std::bitset<AreaPlan::tiles * AreaPlan::layers>; // the lower layer's rows of z, then the upper's
    struct Place {
        int slot;   // 0 to 255
        int region; // 0 to 255
        auto operator<=>(const Place &) const = default;
    };

    // Whether the tile is new there.
    bool add(Place place, PlanTile tile, int layer);
    bool has(Place place, PlanTile tile, int layer) const;
    // What slot 0 saw becomes the slot's. True when there was any.
    bool take_unsaved(int slot);

    // The whole of it as a file's bytes, and back; nothing when they are not such a file.
    std::vector<std::byte> file_bytes() const;
    static std::optional<MapSeen> from_file(std::span<const std::byte> bytes);

    // One slot's areas, for a save state, and adding them: loading an earlier
    // state does not forget what was seen since. False when they are not that.
    std::vector<std::byte> slot_bytes(int slot) const;
    bool add_slot_bytes(int slot, std::span<const std::byte> bytes);

private:
    std::map<Place, Tiles> seen_;
};
} // namespace kf

#endif // KF_PLATFORM_MAP_SEEN_H
