#ifndef KF_RUNTIME_SCENE_RECORDER_H
#define KF_RUNTIME_SCENE_RECORDER_H
// What a drawing packet leaves out of the face GAME made it from: where its
// corners are in the world, to a fraction of a pixel, the light they were lit
// with and the model they belong to. The geometry library reports each point
// and colour it works out by the address it writes it to; GAME reports, by
// hooks (kf/platform/game_hooks.h), what it is drawing and which points each
// packet took. The runtime asks for a packet's face as it draws the packet.
// Game thread. Knows no graphics API.

#include "../renderer/vertex_carry.h"

#include <kf/platform/game_hooks.h>
#include <kf/renderer/faces.h>
#include <kf/renderer/frontend.h>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace kf::psx {
// The geometry coprocessor's registers, as the library calls set them.
struct GeometryState {
    MATRIX rotation, light, color;
    s32 back[3], far[3];
    s32 offset_x, offset_y; // Q16
    u16 screen;
    s16 depth_a;
    s32 depth_b;
    // rotation's translation with the fraction RotTrans dropped, when it came from there.
    std::array<double, 3> translation;
};

enum class DrawnSpace : u8 {
    view,     // moves with the view: the weapon in the hand, a menu's item
    world,
    backdrop, // the sky: turns with the view, is never nearer to it
};

// How the game lights and fogs a map tile, from its light record.
struct TileLight {
    const void *record; // null: no tile there
    MATRIX color;
    LightColor ambient;
    Fog fog;
};

// Where a map tile stands: its model's origin in the world, and how many quarters it is turned.
struct TilePlace {
    std::array<int, 3> origin;
    int quarter_turns;
    // A place of its model's, in the world.
    [[nodiscard]] std::array<int, 3> in_world(const std::array<float, 3> &local) const;
};

// A point the library projected, before it was rounded.
struct ScenePoint {
    std::array<float, 3> camera, local; // camera space, model space
    float x = 0, y = 0;                 // the picture's pixels
    int depth_cue = 0;                  // the library's, 0..4096
};
// A colour the library lit.
struct SceneLight {
    std::array<float, 3> normal;
    std::array<u8, 3> tint, clear; // the colour lit, and lit but not yet fogged
};
struct SceneFace {
    std::array<ScenePoint, 4> points;
    unsigned corners = 0; // 3 or 4
    DrawnSpace space = DrawnSpace::view;
    u16 part = 0, light_set = 0; // as DrawFace's
    bool fogged = false;
    std::array<std::array<float, 3>, 4> back{}; // each point's way back: model space, or the screen's in the view's
    // The library cut the face at the edges of the view into several packets. The first
    // stands for the whole face, drawn from this; the others are not drawn.
    struct Whole {
        std::array<std::array<float, 2>, 4> uv;
        std::array<std::array<u8, 3>, 4> colors;
        SceneLight light;
    };
    std::optional<Whole> whole;
    bool hidden = false;
    bool flat = false;      // placed on the screen without a projection
    bool one_sided = false; // it turns its back to the eye in some pictures between updates, or shows only in the water
    PartOwner owner{};      // what it is of
    std::optional<TilePlace> tile; // and the map tile it is of
};
// By what the recorder says a face turns its back to the eye.
struct FaceJudging {
    bool fractions = false;       // its corners' true places; else the game's whole pixels
    bool between_updates = false; // it is kept while it faces the last update's eye or this one's
};
// What a finished picture's faces refer to.
struct Scene {
    std::optional<CameraPose> camera;
    std::vector<PartMove> parts;
    std::vector<LightSet> light_sets;
    WaterTime water;
    std::optional<float> mirror_height; // GameFrame's
    std::vector<PointLight> point_lights;
};

// Who a thing GAME draws is, by its kind and its slot among them; and the kind again.
[[nodiscard]] PartOwner part_owner(KfDrawn what, int slot, int model);
[[nodiscard]] KfDrawn thing_drawn(const PartOwner &owner);

class SceneRecorder {
public:
    // Off, nothing is recorded and packets are drawn as they are.
    void set_enabled(bool enabled);
    [[nodiscard]] bool enabled() const { return enabled_; }
    void judge_faces(FaceJudging judging) { judging_ = judging; }
    // The pictures begun from here on are seen in water at this height too: what faces the eye's
    // mirror image is kept. None: in none.
    void mirror_at(std::optional<float> height) { mirror_height_ = height; }
    // Whether what the game's own view does not reach is drawn: the view turns to it between
    // updates, or water shows it.
    [[nodiscard]] bool draws_beyond_view() const { return judging_.between_updates || mirrored_eye_.has_value(); }

    // GAME's side. A picture of the world begins, seen from camera.
    void begin(const CameraPose &camera);
    // What is drawn from here on. owner: who a model is (VertexCarry); tag 0 for the rest.
    void drawing(DrawnSpace space, PartOwner owner);
    // A map tile is drawn from here on: its light in the middle, those around it as LightSet::around
    // has them. Until drawing or the next tile; alone draws it by its own light.
    void tile(const std::array<TileLight, 9> &around);
    void tile_alone();
    // Where the tile drawn from here on stands. Until drawing or the next one.
    void tile_at(const TilePlace &place) { tile_place_ = place; }
    // The vertices about to be projected, all of one model.
    void vertices(std::span<const SVECTOR> posed, FogCurve curve, const GeometryState &state);
    // The vertices about to be placed on the screen without a projection, each written to its place in
    // projected.
    struct Projected {
        const void *first;
        std::size_t stride;
    };
    void vertices_on_screen(std::span<const SVECTOR> posed, Projected projected, const GeometryState &state);
    // Whether the face of these projected corners, or the polygon last given to clipped, turns its back
    // to the eye. None when a corner is not known, or whole pixels are to say. Asked before face or
    // clipped_face.
    [[nodiscard]] std::optional<bool> turned_away(std::span<const void *const> corners);
    [[nodiscard]] std::optional<bool> clipped_turned_away();
    // packet's corners are the points written to these addresses.
    void face(const void *packet, std::span<const void *const> corners, const GeometryState &state);
    // The first packet of the polygon last given to clipped, lit as the colour written to
    // shade, and each of the rest.
    void clipped_face(const void *packet, const void *shade, const GeometryState &state);
    void clipped_rest(const void *packet);

    // The library's side.
    void projected(const void *out, const SVECTOR &vertex, const ScenePoint &point);
    void clipped(std::span<const SVECTOR *const> vertices, std::span<const ScenePoint> points,
                  std::span<const std::array<float, 2>> uvs);
    void lit(const void *out, const SceneLight &light);
    // The colour at in was fogged and written to out.
    void fogged(const void *in, const void *out);

    // The camera of the picture begun; none between pictures.
    [[nodiscard]] const std::optional<CameraPose> &camera() const { return camera_; }
    // The runtime's side: null when nothing is known of the packet, or the colour.
    [[nodiscard]] const SceneFace *face_of(const void *packet) const;
    [[nodiscard]] const SceneLight *light_of(const void *color) const;
    // The scene of the packets recorded since begin; a new picture starts.
    [[nodiscard]] Scene finish();
    // The picture before was of another game: nothing is carried on from it.
    void start_afresh();

private:
    u16 light_set_for(const GeometryState &state);
    u16 tile_light_set(const TileLight &light);

    void forget_vertices();
    void carry_on_screen(std::span<const std::array<float, 2>> points);
    struct Corner {
        ScenePoint point;
        std::array<float, 3> back;
    };
    // The corner from the last update's eye, along this one's camera's axes or the world's: all of a face's alike.
    [[nodiscard]] std::array<double, 3> from_last_eye(const Corner &corner, const CameraPose &last, const CameraPose &now) const;
    [[nodiscard]] std::optional<bool> judge(std::span<const Corner> corners);
    // Whether the face shows its front to the eye's image in the water.
    [[nodiscard]] bool faces_mirror(std::span<const Corner> corners) const;
    [[nodiscard]] std::array<float, 3> way_back(const SVECTOR &vertex) const;

    struct Clipped {
        std::array<ScenePoint, 4> points;
        std::array<std::array<float, 3>, 4> back;
        std::array<std::array<float, 2>, 4> uvs;
        unsigned corners = 0;
        bool shown = false; // its first packet stands for all of it
    };
    bool enabled_ = false;
    FaceJudging judging_;
    bool flat_ = false;      // the vertices were placed without a projection
    bool one_sided_ = false; // the face last judged
    std::optional<CameraPose> camera_;
    std::optional<float> mirror_height_;
    std::optional<std::array<double, 3>> mirrored_eye_; // the eye's image, in camera_'s space
    DrawnSpace space_ = DrawnSpace::view;
    PartOwner owner_{};
    FogCurve curve_ = FogCurve::none;
    std::span<const SVECTOR> posed_;
    u16 part_ = 0;
    std::span<const std::array<float, 3>> back_;
    std::vector<std::array<float, 3>> screen_back_;
    Clipped clipped_;
    VertexCarry carry_;
    std::vector<LightSet> light_sets_;
    std::optional<std::array<TileLight, 9>> tile_;
    std::optional<TilePlace> tile_place_;
    struct TileLightSet {
        const void *record;
        FogCurve curve;
        u16 light_set;
    };
    std::vector<TileLightSet> tile_light_sets_; // of this picture
    std::unordered_map<const void *, Corner> points_;
    std::unordered_map<const void *, SceneLight> lights_;
    std::unordered_map<const void *, SceneFace> faces_;
};

// What a picture's faces take from the scene, beside where they are seen from.
struct SceneDetail {
    bool perspective = false; // textures in perspective; the depth buffer needs it
    bool subpixel = false;    // corners keep their fractions
};
// The packet's face as scene places it. lights: each corner's colour, null for one the
// library did not light.
[[nodiscard]] DrawFace placed_face(DrawFace packet, const SceneFace &scene, std::span<const SceneLight *const> lights,
                                   SceneDetail detail);

// The one GAME draws through.
SceneRecorder &scene_recorder();
} // namespace kf::psx

#endif // KF_RUNTIME_SCENE_RECORDER_H
