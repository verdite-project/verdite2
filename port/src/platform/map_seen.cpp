#include <kf/platform/map_seen.h>

#include <algorithm>
#include <array>

namespace kf {
namespace {
constexpr std::size_t layer_bytes = AreaPlan::tiles / 8, tile_bytes = layer_bytes * AreaPlan::layers;
// The file: this, a version, a count of 16 bits, then for each its slot, area and tiles. In version 1,
// main's, a tile is one bit for both layers.
constexpr std::array<std::byte, 7> file_start = {std::byte{'K'}, std::byte{'F'}, std::byte{'2'}, std::byte{'F'},
                                                 std::byte{'O'}, std::byte{'G'}, std::byte{0}};
constexpr std::byte shared_layers_version{1}, version{2};
constexpr std::size_t header_bytes = file_start.size() + 3, record_bytes = 2 + tile_bytes, most_records = 0xFFFF;

bool on_plan(PlanTile tile, int layer) {
    return layer >= 0 && layer < AreaPlan::layers && tile.x >= 0 && tile.z >= 0 && tile.x < AreaPlan::side &&
           tile.z < AreaPlan::side;
}
std::size_t bit_of(PlanTile tile, int layer) {
    return static_cast<std::size_t>(layer) * AreaPlan::tiles + static_cast<std::size_t>(tile.z) * AreaPlan::side +
           static_cast<std::size_t>(tile.x);
}

void append(std::vector<std::byte> &out, const MapSeen::Tiles &tiles) {
    const std::size_t start = out.size();
    out.resize(start + tile_bytes);
    for (std::size_t bit = 0; bit < tiles.size(); ++bit)
        if (tiles.test(bit))
            out[start + bit / 8] |= std::byte{1} << (bit % 8);
}

MapSeen::Tiles tiles_from(std::span<const std::byte> bytes) {
    MapSeen::Tiles tiles;
    for (std::size_t bit = 0; bit < tiles.size(); ++bit)
        tiles.set(bit, (bytes[bit / 8] >> (bit % 8) & std::byte{1}) != std::byte{0});
    return tiles;
}
} // namespace

bool MapSeen::add(Place place, PlanTile tile, int layer) {
    if (!on_plan(tile, layer))
        return false;
    auto bit = seen_[place][bit_of(tile, layer)];
    if (bit)
        return false;
    bit = true;
    return true;
}

bool MapSeen::has(Place place, PlanTile tile, int layer) const {
    const auto found = seen_.find(place);
    return found != seen_.end() && on_plan(tile, layer) && found->second.test(bit_of(tile, layer));
}

bool MapSeen::take_unsaved(int slot) {
    if (slot == 0)
        return false;
    std::map<Place, Tiles> kept;
    bool any = false;
    for (const auto &[place, tiles] : seen_) {
        any = any || place.slot == 0;
        kept[{place.slot == 0 ? slot : place.slot, place.region}] |= tiles;
    }
    seen_ = std::move(kept);
    return any;
}

std::vector<std::byte> MapSeen::file_bytes() const {
    const std::size_t count = std::min(seen_.size(), most_records);
    std::vector<std::byte> out(file_start.begin(), file_start.end());
    out.reserve(header_bytes + count * record_bytes);
    out.push_back(version);
    out.push_back(static_cast<std::byte>(count & 0xFF));
    out.push_back(static_cast<std::byte>(count >> 8));
    std::size_t written = 0;
    for (const auto &[place, tiles] : seen_) {
        if (written++ == count)
            break;
        out.push_back(static_cast<std::byte>(place.slot));
        out.push_back(static_cast<std::byte>(place.region));
        append(out, tiles);
    }
    return out;
}

std::optional<MapSeen> MapSeen::from_file(std::span<const std::byte> bytes) {
    if (bytes.size() < header_bytes || !std::ranges::equal(bytes.first(file_start.size()), file_start))
        return std::nullopt;
    const std::byte written_as = bytes[file_start.size()];
    if (written_as != version && written_as != shared_layers_version)
        return std::nullopt;
    const std::size_t count = std::to_integer<std::size_t>(bytes[header_bytes - 2]) |
                              std::to_integer<std::size_t>(bytes[header_bytes - 1]) << 8;
    const std::size_t each = 2 + (written_as == version ? tile_bytes : layer_bytes);
    if (bytes.size() < header_bytes + count * each)
        return std::nullopt;
    MapSeen out;
    for (std::size_t i = 0; i < count; ++i) {
        const auto record = bytes.subspan(header_bytes + i * each, each);
        std::vector<std::byte> tiles(record.begin() + 2, record.end());
        if (written_as == shared_layers_version)
            tiles.insert(tiles.end(), record.begin() + 2, record.end());
        out.seen_[{std::to_integer<int>(record[0]), std::to_integer<int>(record[1])}] |= tiles_from(tiles);
    }
    return out;
}

std::vector<std::byte> MapSeen::slot_bytes(int slot) const {
    std::vector<std::byte> out;
    for (const auto &[place, tiles] : seen_) {
        if (place.slot != slot)
            continue;
        out.push_back(static_cast<std::byte>(place.region));
        append(out, tiles);
    }
    return out;
}

bool MapSeen::add_slot_bytes(int slot, std::span<const std::byte> bytes) {
    constexpr std::size_t area_bytes = 1 + tile_bytes;
    if (bytes.size() % area_bytes != 0)
        return false;
    for (; !bytes.empty(); bytes = bytes.subspan(area_bytes))
        seen_[{slot, std::to_integer<int>(bytes[0])}] |= tiles_from(bytes.subspan(1, tile_bytes));
    return true;
}
} // namespace kf
