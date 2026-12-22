#include "scene_recorder.h"

#include <kf/renderer/constants.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>

namespace kf::psx {
namespace {
constexpr float cue_unity = 4096;

std::array<double, 3> in_camera(const SVECTOR &vertex, const GeometryState &state) {
    constexpr double rotation_unity = 4096;
    std::array<double, 3> out{};
    for (std::size_t row = 0; row < out.size(); ++row) {
        const auto &m = state.rotation.m[row];
        out[row] = (m[0] * vertex.vx + m[1] * vertex.vy + m[2] * vertex.vz) / rotation_unity + state.translation[row];
    }
    return out;
}

// Where the vertex is on the screen. Nearer than half the screen's distance the library enlarges no further.
std::array<float, 2> on_screen(const SVECTOR &vertex, const GeometryState &state) {
    constexpr double q16 = 65536, greatest_scale = 2;
    const std::array<double, 3> camera = in_camera(vertex, state);
    const double scale = camera[2] * greatest_scale > state.screen ? state.screen / camera[2] : greatest_scale;
    return {static_cast<float>(camera[0] * scale + state.offset_x / q16),
            static_cast<float>(camera[1] * scale + state.offset_y / q16)};
}

// Twice the area of the screen's triangle, above 0 when it faces the eye: the library's NormalClip.
double area(const ScenePoint &a, const ScenePoint &b, const ScenePoint &c) {
    const double ax = a.x, ay = a.y;
    return (b.x - ax) * (c.y - ay) - (c.x - ax) * (b.y - ay);
}

// Above 0 when the triangle, seen from the origin, faces it. Unlike the area it holds behind the eye.
double facing(const std::array<double, 3> &a, const std::array<double, 3> &b, const std::array<double, 3> &c) {
    return a[0] * (b[1] * c[2] - b[2] * c[1]) + a[1] * (b[2] * c[0] - b[0] * c[2]) + a[2] * (b[0] * c[1] - b[1] * c[0]);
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
    mirrored_eye_.reset();
    // The world's y is down: an eye above the water is less.
    const auto eye_height = static_cast<double>(camera.position.vy);
    if (!mirror_height_ || eye_height >= *mirror_height_)
        return;
    constexpr double rotation_unity = 4096;
    const double down = 2 * (*mirror_height_ - eye_height) / rotation_unity;
    mirrored_eye_ = {down * camera.view.m[0][1], down * camera.view.m[1][1], down * camera.view.m[2][1]};
}

void SceneRecorder::drawing(DrawnSpace space, PartOwner owner) {
    space_ = space;
    owner_ = owner;
    tile_.reset();
    tile_place_.reset();
}

void SceneRecorder::tile(const std::array<TileLight, 9> &around) {
    tile_alone();
    const TileLight &own = around[4];
    const auto differs = [&](const TileLight &light) { return light.record && light.record != own.record; };
    if (enabled_ && own.record && std::ranges::any_of(around, differs))
        tile_ = around;
}

namespace {
constexpr int slots_per_kind = 0x1000; // more than any kind has
}
PartOwner part_owner(KfDrawn what, int slot, int model) {
    return {static_cast<u16>(what * slots_per_kind + slot), static_cast<u32>(model)};
}
KfDrawn thing_drawn(const PartOwner &owner) { return static_cast<KfDrawn>(owner.tag / slots_per_kind); }

std::array<int, 3> TilePlace::in_world(const std::array<float, 3> &local) const {
    const int x = static_cast<int>(local[0]), y = static_cast<int>(local[1]), z = static_cast<int>(local[2]);
    // As matrix_rotate_quarter_turns turns it.
    switch (quarter_turns & 3) {
    case 1: return {origin[0] + z, origin[1] + y, origin[2] - x};
    case 2: return {origin[0] - x, origin[1] + y, origin[2] - z};
    case 3: return {origin[0] - z, origin[1] + y, origin[2] + x};
    default: return {origin[0] + x, origin[1] + y, origin[2] + z};
    }
}

void SceneRecorder::tile_alone() { tile_.reset(); }

void SceneRecorder::forget_vertices() {
    points_.clear(); // the game writes every model's points to the same place
    posed_ = {};
    back_ = {};
    part_ = 0;
    flat_ = false;
    one_sided_ = false;
}

void SceneRecorder::vertices_on_screen(std::span<const SVECTOR> posed, Projected projected, const GeometryState &state) {
    if (!enabled_)
        return;
    forget_vertices();
    curve_ = FogCurve::none;
    flat_ = true;
    posed_ = posed;
    std::vector<std::array<float, 2>> places;
    places.reserve(posed.size());
    std::vector<ScenePoint> points(posed.size());
    for (std::size_t i = 0; i < posed.size(); ++i) {
        const std::array<double, 3> at = in_camera(posed[i], state);
        points[i].x = static_cast<float>(at[0]);
        points[i].y = static_cast<float>(at[1]);
        places.push_back({points[i].x, points[i].y});
    }
    carry_on_screen(places);
    for (std::size_t i = 0; i < posed.size(); ++i)
        points_.insert_or_assign(static_cast<const std::byte *>(projected.first) + i * projected.stride,
                                 Corner{points[i], way_back(posed[i])});
}

void SceneRecorder::vertices(std::span<const SVECTOR> posed, FogCurve curve, const GeometryState &state) {
    if (!enabled_)
        return;
    forget_vertices();
    curve_ = curve;
    posed_ = posed;
    if (space_ == DrawnSpace::backdrop)
        part_ = carry_.add_backdrop();
    if (space_ == DrawnSpace::view && owner_.tag != 0) {
        std::vector<std::array<float, 2>> places(posed.size());
        std::ranges::transform(posed, places.begin(), [&](const SVECTOR &vertex) { return on_screen(vertex, state); });
        carry_on_screen(places);
    }
    if (space_ != DrawnSpace::world)
        return;
    const CarriedModel carried = carry_.carry_model(owner_, state.rotation, state.translation, posed);
    part_ = carried.part;
    back_ = carried.back;
}

// What moves with the view goes from its place on the screen to the next.
void SceneRecorder::carry_on_screen(std::span<const std::array<float, 2>> points) {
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
    points_.insert_or_assign(out, Corner{point, way_back(vertex)});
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

std::array<double, 3> SceneRecorder::from_last_eye(const Corner &corner, const CameraPose &last,
                                                   const CameraPose &now) const {
    const auto place = [](const VECTOR &v) {
        return std::array{static_cast<double>(v.vx), static_cast<double>(v.vy), static_cast<double>(v.vz)};
    };
    const std::array<double, 3> eye = place(last.position), eye_now = place(now.position);
    std::array<double, 3> out{};
    if (part_ != 0) {
        // Where the model stood, and how it was posed.
        const std::array<float, 12> &stood = std::get<ModelMove>(carry_.parts()[part_ - 1U]).before;
        for (std::size_t row = 0; row < out.size(); ++row) {
            out[row] = stood[row * 4 + 3] - eye[row];
            for (std::size_t axis = 0; axis < 3; ++axis)
                out[row] += static_cast<double>(stood[row * 4 + axis]) * (corner.point.local[axis] + corner.back[axis]);
        }
        return out;
    }
    constexpr double rotation_unity = 4096;
    for (std::size_t row = 0; row < out.size(); ++row) {
        out[row] = corner.point.camera[row];
        for (std::size_t axis = 0; axis < 3; ++axis)
            out[row] += now.view.m[row][axis] / rotation_unity * (eye_now[axis] - eye[axis]);
    }
    return out;
}

bool SceneRecorder::faces_mirror(std::span<const Corner> corners) const {
    if (!mirrored_eye_)
        return false;
    std::array<std::array<double, 3>, 4> seen{};
    for (std::size_t i = 0; i < corners.size(); ++i)
        for (std::size_t axis = 0; axis < 3; ++axis)
            seen[i][axis] = static_cast<double>(corners[i].point.camera[axis]) - (*mirrored_eye_)[axis];
    const double both = facing(seen[0], seen[1], seen[2]) + (corners.size() > 3 ? facing(seen[1], seen[3], seen[2]) : 0);
    return both > 0;
}

std::optional<bool> SceneRecorder::judge(std::span<const Corner> corners) {
    // A quad's halves: 0 1 2 and 1 3 2.
    const auto both = [&](const auto &half) {
        return half(corners[0], corners[1], corners[2]) + (corners.size() > 3 ? half(corners[1], corners[3], corners[2]) : 0);
    };
    const auto near = [](const Corner &corner) { return corner.point.camera[2] < render_near_depth; };
    const auto exact = [](const Corner &corner) {
        return std::array<double, 3>{corner.point.camera[0], corner.point.camera[1], corner.point.camera[2]};
    };
    const bool on_the_screen = flat_ || std::ranges::none_of(corners, near);
    const double now = on_the_screen
                           ? both([](const Corner &a, const Corner &b, const Corner &c) { return area(a.point, b.point, c.point); })
                           : both([&](const Corner &a, const Corner &b, const Corner &c) { return facing(exact(a), exact(b), exact(c)); });
    one_sided_ = false;
    const std::optional<CameraPose> &last = carry_.last_camera();
    if (judging_.between_updates && !flat_ && space_ == DrawnSpace::world && camera_ && last) {
        const auto seen = [&](const Corner &corner) { return from_last_eye(corner, *last, *camera_); };
        const double before = both([&](const Corner &a, const Corner &b, const Corner &c) {
            return facing(seen(a), seen(b), seen(c));
        });
        one_sided_ = (now > 0) != (before > 0);
    }
    if (now <= 0 && !one_sided_ && !flat_ && space_ == DrawnSpace::world)
        one_sided_ = faces_mirror(corners);
    return now <= 0 && !one_sided_;
}

std::optional<bool> SceneRecorder::turned_away(std::span<const void *const> corners) {
    std::array<Corner, 4> known;
    if (!enabled_ || !judging_.fractions || corners.size() < 3 || corners.size() > known.size())
        return std::nullopt;
    for (std::size_t i = 0; i < corners.size(); ++i) {
        const auto found = points_.find(corners[i]);
        if (found == points_.end())
            return std::nullopt;
        known[i] = found->second;
    }
    return judge(std::span{known}.first(corners.size()));
}

std::optional<bool> SceneRecorder::clipped_turned_away() {
    if (!enabled_ || !judging_.fractions || clipped_.corners < 3)
        return std::nullopt;
    std::array<Corner, 4> known;
    for (unsigned i = 0; i < clipped_.corners; ++i)
        known[i] = {clipped_.points[i], clipped_.back[i]};
    return judge(std::span{known}.first(clipped_.corners));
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
    out.one_sided = one_sided_;
    out.owner = owner_;
    out.tile = tile_place_;
    if (flat_) {
        out.space = DrawnSpace::view;
        out.flat = true;
    } else {
        out.light_set = light_set_for(state);
        out.fogged = curve_ != FogCurve::none;
    }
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
    out.one_sided = one_sided_;
    out.owner = owner_;
    out.tile = tile_place_;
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
    forget_vertices();
    clipped_ = {};
    drawing(DrawnSpace::view, {});
    return out;
}

void SceneRecorder::start_afresh() {
    static_cast<void>(finish());
    carry_ = {};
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
    if (scene.flat)
        detail.perspective = false;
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
    face.water = scene.space == DrawnSpace::world ? WaterRole::reflected : WaterRole::none;
    face.one_sided = scene.one_sided;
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
