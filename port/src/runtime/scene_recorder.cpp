#include "scene_recorder.h"

#include <kf/renderer/constants.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

namespace kf::psx {
namespace {
constexpr float cue_unity = 4096;

// Where the vertex is on the screen; none too near the camera to say.
std::optional<std::array<float, 2>> on_screen(const SVECTOR &vertex, const GeometryState &state) {
    constexpr double rotation_unity = 4096, q16 = 65536;
    std::array<double, 3> camera{};
    for (std::size_t row = 0; row < camera.size(); ++row) {
        const auto &m = state.rotation.m[row];
        camera[row] = (m[0] * vertex.vx + m[1] * vertex.vy + m[2] * vertex.vz) / rotation_unity + state.translation[row];
    }
    if (camera[2] * 2 <= state.screen)
        return std::nullopt;
    return std::array{static_cast<float>(camera[0] * state.screen / camera[2] + state.offset_x / q16),
                      static_cast<float>(camera[1] * state.screen / camera[2] + state.offset_y / q16)};
}

bool same(const MATRIX &a, const MATRIX &b) { return std::memcmp(a.m, b.m, sizeof a.m) == 0; }

bool same(const LightSet &a, const LightSet &b) {
    return same(a.lights, b.lights) && same(a.color_matrix, b.color_matrix) && same(a.model, b.model) &&
           a.ambient.r == b.ambient.r && a.ambient.g == b.ambient.g && a.ambient.b == b.ambient.b &&
           a.fog.curve == b.fog.curve && a.fog.slope == b.fog.slope && a.around == b.around;
}
} // namespace

void SceneRecorder::set_enabled(bool enabled) {
    if (enabled_ && !enabled)
        static_cast<void>(finish());
    enabled_ = enabled;
}

void SceneRecorder::begin(const CameraPose &camera) {
    if (!enabled_)
        return;
    camera_ = camera;
    carry_.begin_update();
    carry_.seen_from(camera);
}

void SceneRecorder::drawing(DrawnSpace space, PartOwner owner) {
    space_ = space;
    owner_ = owner;
    tile_.reset();
}

void SceneRecorder::tile(const std::array<TileLight, 9> &around) {
    tile_alone();
    const TileLight &own = around[4];
    const auto differs = [&](const TileLight &light) { return light.record && light.record != own.record; };
    if (enabled_ && own.record && std::ranges::any_of(around, differs))
        tile_ = around;
}

void SceneRecorder::tile_alone() { tile_.reset(); }

void SceneRecorder::vertices_on_screen() {
    points_.clear(); // the game writes every model's points to the same place
    posed_ = {};
    back_ = {};
    part_ = 0;
}

void SceneRecorder::vertices(std::span<const SVECTOR> posed, FogCurve curve, const GeometryState &state) {
    if (!enabled_)
        return;
    vertices_on_screen();
    curve_ = curve;
    posed_ = posed;
    if (space_ == DrawnSpace::backdrop)
        part_ = carry_.add_backdrop();
    if (space_ == DrawnSpace::view)
        carry_on_screen(state);
    if (space_ != DrawnSpace::world)
        return;
    const CarriedModel carried = carry_.carry_model(owner_, state.rotation, state.translation, posed);
    part_ = carried.part;
    back_ = carried.back;
}

// What moves with the view goes from its place on the screen to the next.
void SceneRecorder::carry_on_screen(const GeometryState &state) {
    if (owner_.tag == 0)
        return;
    std::vector<std::array<float, 2>> points;
    points.reserve(posed_.size());
    for (const SVECTOR &vertex : posed_) {
        const std::optional<std::array<float, 2>> point = on_screen(vertex, state);
        if (!point)
            return;
        points.push_back(*point);
    }
    screen_back_.clear();
    for (const std::array<float, 2> &back : carry_.carry_screen(owner_, points))
        screen_back_.push_back({back[0], back[1], 0});
    back_ = screen_back_;
}

std::array<float, 3> SceneRecorder::way_back(const SVECTOR &vertex) const {
    constexpr std::less<const SVECTOR *> before;
    if (back_.empty() || before(&vertex, posed_.data()) || !before(&vertex, posed_.data() + posed_.size()))
        return {};
    return back_[static_cast<std::size_t>(&vertex - posed_.data())];
}

void SceneRecorder::projected(const void *out, const SVECTOR &vertex, const ScenePoint &point) {
    if (!enabled_)
        return;
    points_.insert_or_assign(out, Point{point, way_back(vertex)});
}

void SceneRecorder::clipped(std::span<const SVECTOR *const> vertices, std::span<const ScenePoint> points,
                            std::span<const std::array<float, 2>> uvs) {
    if (!enabled_)
        return;
    clipped_.shown = false;
    clipped_.corners = static_cast<unsigned>(std::min({vertices.size(), points.size(), uvs.size(), clipped_.points.size()}));
    std::copy_n(points.begin(), clipped_.corners, clipped_.points.begin());
    std::copy_n(uvs.begin(), clipped_.corners, clipped_.uvs.begin());
    for (unsigned i = 0; i < clipped_.corners; ++i)
        clipped_.back[i] = way_back(*vertices[i]);
}

void SceneRecorder::lit(const void *out, const SceneLight &light) {
    if (enabled_)
        lights_.insert_or_assign(out, light);
}

void SceneRecorder::fogged(const void *in, const void *out) {
    if (const SceneLight *light = light_of(in)) {
        const SceneLight copy = *light; // the map may grow under it
        lights_.insert_or_assign(out, copy);
    }
}

// The light set of a tile's record, for the tiles beside it.
u16 SceneRecorder::tile_light_set(const TileLight &light) {
    if (!light.record)
        return 0;
    const auto known = std::ranges::find_if(tile_light_sets_, [&](const TileLightSet &set) {
        return set.record == light.record && set.curve == light.fog.curve;
    });
    if (known != tile_light_sets_.end())
        return known->light_set;
    if (light_sets_.size() >= 0xffff)
        return 0;
    LightSet set{};
    set.color_matrix = light.color;
    set.ambient = light.ambient;
    set.fog = light.fog;
    light_sets_.push_back(set);
    tile_light_sets_.push_back({light.record, light.fog.curve, static_cast<u16>(light_sets_.size())});
    return tile_light_sets_.back().light_set;
}

u16 SceneRecorder::light_set_for(const GeometryState &state) {
    LightSet set{};
    set.lights = state.light;
    set.color_matrix = state.color;
    set.ambient = {state.back[0], state.back[1], state.back[2]};
    set.model = state.rotation;
    set.fog = {curve_, static_cast<float>(state.depth_a)};
    if (tile_)
        std::ranges::transform(*tile_, set.around.begin(), [this](const TileLight &light) { return tile_light_set(light); });
    if (light_sets_.empty() || !same(light_sets_.back(), set)) {
        if (light_sets_.size() >= 0xffff)
            return 0;
        light_sets_.push_back(set);
    }
    return static_cast<u16>(light_sets_.size());
}

void SceneRecorder::face(const void *packet, std::span<const void *const> corners, const GeometryState &state) {
    if (!enabled_)
        return;
    SceneFace out;
    out.corners = static_cast<unsigned>(std::min(corners.size(), out.points.size()));
    for (unsigned i = 0; i < out.corners; ++i) {
        const auto found = points_.find(corners[i]);
        if (found == points_.end())
            return; // not projected: placed on the screen as it is
        out.points[i] = found->second.point;
        out.back[i] = found->second.back;
    }
    out.space = space_;
    out.part = part_;
    out.light_set = light_set_for(state);
    out.fogged = curve_ != FogCurve::none;
    faces_.insert_or_assign(packet, out);
}

void SceneRecorder::clipped_face(const void *packet, const void *shade, const GeometryState &state) {
    const SceneLight *light = light_of(shade);
    if (!enabled_ || clipped_.corners < 3 || !light)
        return;
    SceneFace out;
    out.points = clipped_.points;
    out.back = clipped_.back;
    out.corners = clipped_.corners;
    out.space = space_;
    out.part = part_;
    out.light_set = light_set_for(state);
    out.fogged = curve_ != FogCurve::none;
    SceneFace::Whole &whole = out.whole.emplace(SceneFace::Whole{clipped_.uvs, {}, *light});
    for (unsigned i = 0; i < out.corners; ++i) {
        const float kept = 1 - static_cast<float>(fog_cue(curve_, out.points[i].depth_cue)) / cue_unity;
        for (std::size_t channel = 0; channel < 3; ++channel)
            whole.colors[i][channel] =
                static_cast<u8>(static_cast<float>(light->clear[channel]) * std::clamp(kept, 0.0f, 1.0f));
    }
    faces_.insert_or_assign(packet, out);
    clipped_.shown = true;
}

void SceneRecorder::clipped_rest(const void *packet) {
    if (!enabled_ || !clipped_.shown)
        return;
    SceneFace out;
    out.hidden = true;
    faces_.insert_or_assign(packet, out);
}

const SceneFace *SceneRecorder::face_of(const void *packet) const {
    const auto found = faces_.find(packet);
    return found == faces_.end() ? nullptr : &found->second;
}

const SceneLight *SceneRecorder::light_of(const void *color) const {
    const auto found = lights_.find(color);
    return found == lights_.end() ? nullptr : &found->second;
}

Scene SceneRecorder::finish() {
    Scene out;
    if (camera_) {
        out.camera = camera_;
        const std::span<const PartMove> parts = carry_.parts();
        out.parts.assign(parts.begin(), parts.end());
    }
    out.light_sets = std::move(light_sets_);
    light_sets_.clear();
    tile_light_sets_.clear();
    camera_.reset();
    faces_.clear();
    lights_.clear();
    vertices_on_screen();
    clipped_ = {};
    drawing(DrawnSpace::view, {});
    return out;
}

namespace {
void set_corner(Vertex &corner, const ScenePoint &point, const std::array<float, 3> &back, DrawnSpace space,
                SceneDetail detail) {
    if (detail.subpixel) {
        corner.x = point.x;
        corner.y = point.y;
    }
    if (detail.perspective)
        corner.w = std::max(point.camera[2], render_near_depth);
    corner.bx = back[0];
    corner.by = back[1];
    corner.bz = back[2];
    if (space == DrawnSpace::view)
        return; // it stays put: drawn from its place on the screen
    corner.cx = point.camera[0];
    corner.cy = point.camera[1];
    corner.cz = point.camera[2] != 0 ? point.camera[2] : -1; // 0 would be a corner that stays put
    const std::array<float, 3> &placed = space == DrawnSpace::backdrop ? point.camera : point.local;
    corner.lx = placed[0];
    corner.ly = placed[1];
    corner.lz = placed[2];
}

void set_light(Vertex &corner, const SceneLight &light, float unity) {
    corner.nx = light.normal[0];
    corner.ny = light.normal[1];
    corner.nz = light.normal[2];
    corner.clear_r = static_cast<float>(light.clear[0]) / unity;
    corner.clear_g = static_cast<float>(light.clear[1]) / unity;
    corner.clear_b = static_cast<float>(light.clear[2]) / unity;
}

// The polygon the library cut, uncut.
void set_whole(DrawFace &face, const SceneFace &scene, const SceneFace::Whole &whole, float unity, SceneDetail detail) {
    face.shape = scene.corners == 4 ? FaceShape::Quad : FaceShape::Triangle;
    face.shading = FaceShading::Gouraud;
    for (unsigned i = 0; i < scene.corners; ++i) {
        Vertex &corner = face.vertices[i];
        corner.x = detail.subpixel ? scene.points[i].x : std::floor(scene.points[i].x);
        corner.y = detail.subpixel ? scene.points[i].y : std::floor(scene.points[i].y);
        corner.u = whole.uv[i][0];
        corner.v = whole.uv[i][1];
        corner.r = static_cast<float>(whole.colors[i][0]) / unity;
        corner.g = static_cast<float>(whole.colors[i][1]) / unity;
        corner.b = static_cast<float>(whole.colors[i][2]) / unity;
        corner.a = 1;
    }
}
} // namespace

DrawFace placed_face(DrawFace face, const SceneFace &scene, std::span<const SceneLight *const> lights,
                     SceneDetail detail) {
    const float unity = face.material.kind == SurfaceKind::Texture ? texture_color_unity : color8_scale;
    if (scene.whole)
        set_whole(face, scene, *scene.whole, unity, detail);
    else if (static_cast<unsigned>(face.shape) != scene.corners)
        return face;
    // The view's own near faces are drawn as they were: nothing cuts them at the camera.
    const auto near = [](const ScenePoint &point) { return point.camera[2] < render_near_depth; };
    if (scene.space == DrawnSpace::view && std::any_of(scene.points.begin(), scene.points.begin() + scene.corners, near))
        detail.perspective = false;
    bool lit = scene.light_set != 0;
    for (unsigned i = 0; i < scene.corners; ++i) {
        set_corner(face.vertices[i], scene.points[i], scene.back[i], scene.space, detail);
        const SceneLight *light = scene.whole ? &scene.whole->light : i < lights.size() ? lights[i] : nullptr;
        if (light)
            set_light(face.vertices[i], *light, unity);
        lit = lit && light;
        if (light)
            face.tint = light->tint;
    }
    face.part = scene.part;
    face.depth_tested = scene.space != DrawnSpace::backdrop;
    if (lit) {
        face.light_set = scene.light_set;
        face.fogged = scene.fogged;
    }
    return face;
}

SceneRecorder &scene_recorder() {
    static SceneRecorder recorder;
    return recorder;
}
} // namespace kf::psx
