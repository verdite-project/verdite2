#include "water.h"

#include "machine_part.h"
#include "scrolling_textures.h"

#include <kf/platform/game_hooks.h>
#include <kf/renderer/constants.h>

#include <algorithm>
#include <cmath>
#include <span>

namespace kf::psx {
namespace {
constexpr double vblanks_a_second = 60;

// The water's flat models, among those GAME draws its texture on: the flooded cave's near water.
bool is_level(std::span<const ScenePoint> corners) {
    constexpr float level_within = 8; // model units
    const auto [low, high] = std::ranges::minmax(corners, {}, [](const ScenePoint &corner) { return corner.local[1]; });
    return high.local[1] - low.local[1] <= level_within;
}

// Blue at least red over its colours, as main tells the water's palettes from the lava's.
bool is_cool(const TextureSource &source) {
    constexpr int colors = 16;
    const int step = source.format == TextureFormat::Indexed8 ? 256 / colors : 1;
    const std::vector<u16> words = renderer_textures().read({source.palette_x, source.palette_y, colors * step, 1});
    int red = 0, blue = 0;
    for (std::size_t i = 0; i < words.size(); i += static_cast<std::size_t>(step)) {
        red += words[i] & 0x1f;
        blue += words[i] >> 10 & 0x1f;
    }
    return blue >= red;
}

double seconds_an_update() { return kf_hook_update_vblanks() / vblanks_a_second; }
} // namespace

void Water::begin_picture(WaterMap map) {
    ++pictures_;
    if (map == WaterMap::leave)
        return;
    const std::uint64_t stamp = kf_game_map_stamp();
    if (stamp == map_ && !palettes_changed())
        return;
    map_ = stamp;
    judged_.clear();
    read_map();
}

void Water::read_map() {
    field_.build([this](const WaterField::Visitor &visitor) {
        struct Reading {
            Water &water;
            const WaterField::Visitor &visitor;
        } reading{*this, visitor};
        const auto visit = [](const KfMapFace *face, void *context) {
            Reading &to = *static_cast<Reading *>(context);
            MapFace out{};
            out.count = face->count;
            float u = 0, v = 0;
            for (std::size_t i = 0; i < out.count; ++i) {
                std::ranges::copy(face->corners[i], out.corners[i].begin());
                u += face->uv[i][0];
                v += face->uv[i][1];
            }
            const auto count = static_cast<float>(out.count);
            const BlendMode blend = face->see_through ? blend_from_page_selector(face->tpage) : BlendMode::opaque;
            out.water = to.water.water_texture(texture_source_from_selectors(face->tpage, face->clut), blend, u / count,
                                               v / count);
            to.visitor(out);
        };
        kf_game_each_map_face(visit, &reading);
    });
}

bool Water::water_texture(const TextureSource &source, BlendMode blend, float u, float v) {
    if (blend != BlendMode::average && blend != BlendMode::add_quarter)
        return false;
    return scrolling_textures().at(source, u, v) && cool_palette(source);
}

bool Water::cool_palette(const TextureSource &source) {
    if (source.format == TextureFormat::Direct16)
        return true;
    const auto known = std::ranges::find_if(judged_, [&](const Judged &one) { return one.source == source; });
    if (known != judged_.end())
        return known->cool;
    judged_.push_back({source, is_cool(source)});
    return judged_.back().cool;
}

bool Water::palettes_changed() const {
    return std::ranges::any_of(judged_, [](const Judged &one) { return is_cool(one.source) != one.cool; });
}

bool Water::shows(const DrawFace &face, const SceneFace &scene) {
    if (face.material.kind != SurfaceKind::Texture || !face.scrolling)
        return false;
    const bool level_model =
        thing_drawn(scene.owner) == KF_DRAWN_OBJECT && is_level(std::span(scene.points).first(scene.corners));
    if (!scene.tile && !level_model)
        return false;
    const float u = face.scrolling->x, v = face.scrolling->y;
    return water_texture(face.material.source, face.material.blend, u, v);
}

void Water::swell(DrawFace &face, const SceneFace &scene, const CameraPose &camera, SceneDetail detail) const {
    if (!scene.tile)
        return;
    constexpr float unity = 4096;
    // Up in the world, as the camera sees it; the world's y is down.
    const std::array<float, 3> up = {-static_cast<float>(camera.view.m[0][1]) / unity,
                                     -static_cast<float>(camera.view.m[1][1]) / unity,
                                     -static_cast<float>(camera.view.m[2][1]) / unity};
    const double now = pictures_ * seconds_an_update();
    for (std::size_t i = 0; i < scene.corners; ++i) {
        const WorldPlace place = scene.tile->in_world(scene.points[i].local);
        const float rise = field_.rise(place, now), before = field_.rise(place, now - seconds_an_update());
        Vertex &corner = face.vertices[i];
        corner.cx += up[0] * rise;
        corner.cy += up[1] * rise;
        corner.cz += up[2] * rise;
        corner.bx = up[0] * (before - rise);
        corner.by = up[1] * (before - rise);
        corner.bz = up[2] * (before - rise);
        if (detail.perspective)
            corner.w = std::max(corner.cz, render_near_depth);
        if (rise == 0 || corner.cz < render_near_depth)
            continue;
        corner.x = corner.cx * camera.projection.distance / corner.cz + camera.projection.center_x;
        corner.y = corner.cy * camera.projection.distance / corner.cz + camera.projection.center_y;
        if (!detail.subpixel) {
            corner.x = std::floor(corner.x);
            corner.y = std::floor(corner.y);
        }
    }
}

WaterTime Water::time() const {
    constexpr double wraps_after = 100'000; // seconds, for the shader's floats
    return {static_cast<float>(std::fmod(pictures_ * seconds_an_update(), wraps_after)),
            static_cast<float>(seconds_an_update())};
}

Water &water() {
    static Water of_game;
    return of_game;
}

namespace {
std::string capture_water(verdite::ByteWriter &out) {
    out.value(water().pictures());
    return "";
}

std::function<void()> read_water(verdite::ByteReader &in) {
    const auto pictures = in.value<u32>();
    if (!pictures)
        return nullptr;
    return [pictures = *pictures] { water().set_pictures(pictures); };
}
} // namespace

const MachinePart water_part = {"water", capture_water, read_water};
} // namespace kf::psx
