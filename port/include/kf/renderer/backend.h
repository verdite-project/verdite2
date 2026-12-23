#ifndef KF_RENDERER_BACKEND_H
#define KF_RENDERER_BACKEND_H
// What a graphics API implements to draw for the frontend (frontend.h): one
// class per API (Vulkan, later deko3d and citro3d) plus a null one for
// headless runs. Only the frontend calls it.
//
// The frontend hands over finished data: one vertex buffer per game update,
// already in draw order, cut into runs that share a draw state. Everything
// that varies per triangle is a vertex attribute, and
// textures are layers of one array, so a run needs no binds between draws.
#include <kf/renderer/frontend.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct SDL_Window;

namespace kf {

// Texture layers: each decoded page-and-palette pairing is one 256 x 256 RGBA8
// layer (texture_page_extent). Vulkan guarantees 256 array layers. When all are
// in use, the frontend reuses the layer least recently drawn.
inline constexpr int texture_layer_capacity = 256;

enum class VertexTexturing : u8 { Solid, Modulated, Raw };

struct GpuVertex {
    float x, y;                     // screen position at the update's camera
    float w;                        // camera depth, 0: drawn the original (affine) way
    float cx, cy, cz;               // camera-space position, cz = 0: stays put (2D, HUD, held weapon)
    float u, v;                     // 0..1 across the layer
    std::array<u16, 4> uv_bounds;   // the whole face's texel rectangle, for filtering; a scrolling texture's
    std::array<u8, 4> color;        // the game's vertex colour; textured: 128 is unity
    u8 layer;
    VertexTexturing texturing;
    u8 dither;                      // 1: the PS1 dithered this face
    u8 one_sided = 0;               // DrawFace::one_sided
    u16 part;                       // GameFrame::parts index + 1, 0: none (FrameView::motions)
    u8 scroll_rows = 0;             // ScrollingTexture::rows_moved, scaled by FrameView::carry; 0: does not scroll
    u8 water = 0;                   // DrawFace::water
    float lx, ly, lz;               // a model part's vertex in model space
    // The way back to the update before, scaled by FrameView::carry: model space
    // for a model part's vertex, screen pixels (x, y) for a camera-fixed one,
    // the update's camera space for any other.
    float bx, by, bz;
    std::array<u8, 3> clear_color;  // colour before the game's fog
    u8 fogged;                      // DrawFace::fogged: 1 by the light set's fog, 0: colour is drawn as given
    float nx, ny, nz;               // the corner's model-space normal, 4096 = unit
    u16 light_set;                  // FrameView::light_sets index + 1, 0: drawn as color
    u16 last_padding = 0;
    std::array<u8, 3> tint;         // DrawFace::tint
    u8 keep = 255;                  // DrawFace::keep
};

// A light set as this displayed frame shows it, worked out by the frontend.
// A model the frame carries turns its lights with its shown rotation, so they
// stay fixed in the world as the game's do, rather than stepping at each update.
struct ShownLightSet {
    // Row-major. A model-space normal (4096 = unit) to its three light dots
    // (4096 = 1), and those to the colour's intensity (4096 = unity, and the
    // ambient's 255 is 255 x 16), as render_light_normal works them.
    std::array<float, 9> dots_from_model;
    std::array<float, 9> color_matrix;
    std::array<float, 3> ambient;            // 0..255
    std::array<float, 9> normal_to_camera;   // to the shown camera, for point lights
    Fog fog;
    std::array<u16, 9> around;   // as LightSet's
};

// A PointLight as this displayed frame shows it.
struct ShownPointLight {
    std::array<float, 3> place;   // in the shown camera's space
    float radius;
    std::array<float, 3> color;
};

// Fog drawn per pixel, for one update: each light set's (Fog) at the pixel's
// depth or distance. A 2D update (a menu's item model) has none: its faces keep
// the colours the game fogged at their corners.
struct DepthCue {
    bool world = false;
    float projection_distance = 200;     // H
};

// The fixed-function state a run of triangles shares (one pipeline in Vulkan).
// All four PS1 blend modes are hardware blending; nothing reads the screen back.
struct DrawState {
    BlendMode blend;
    bool depth_test;
    bool depth_write;
    bool operator==(const DrawState &) const = default;
};

struct DrawRun {
    DrawState state;
    u32 first_vertex;
    u32 vertex_count;
};

// How faces move from where their update drew them to where this frame shows
// them: row-major 3 x 4 (rotation, then translation in world units).
//   [0]: world vertices of no part, from the update's camera space to the
//        shown camera's;
//   [n], a model: its vertices (lx, ly, lz, plus their way back) from model
//        space to the shown camera's;
//   [n], the dial: its vertices on screen (x, y, 0) to where they are shown.
// Camera-fixed vertices of no part (cz = 0) stay where they are, but for
// their way back.
struct Motion {
    std::array<float, 12> to_shown;
};

// How the uploaded update is seen in this displayed frame.
struct FrameView {
    std::span<const Motion> motions;        // [0]: no part; [n]: GpuVertex::part n
    float carry;                            // how much of each vertex's way back is shown, 0..1
    bool reproject;                         // false: draw x, y as the update projected them
    bool whole_pixels;                      // reprojected positions drop their fractions
    float projection_distance;
    float center_x, center_y;               // in the original 320 columns
    std::array<float, 9> camera_to_world;   // the shown camera, row-major (light occlusion)
    std::array<float, 3> camera_world;      // world units
    std::span<const ShownLightSet> light_sets;   // [n - 1]: GpuVertex::light_set n
    float water_seconds = 0;                 // how far the water's waves have run
    std::optional<float> mirror_height = std::nullopt;   // GameFrame's
    std::span<const ShownPointLight> point_lights{};     // at most most_point_lights
};

// Pictures kept at once (RenderBackend::keep): a menu's, one opened over it, and to spare.
inline constexpr u8 kept_picture_count = 4;

class RenderBackend {
public:
    virtual ~RenderBackend() = default;
    // What to run while it waits; none (nullptr) to wait without it. A backend that never waits
    // long can ignore it.
    virtual void set_wait_tick(WaitTick tick) { static_cast<void>(tick); }
    virtual const char *name() const = 0;
    // The GPU it draws with and its driver, one line, for a problem report.
    virtual std::string gpu() const = 0;
    // What it draws of the options wanted.
    virtual PictureOptions drawable(const PictureOptions &wanted) const = 0;

    [[nodiscard]] virtual bool set_target(int logical_width, int scale) = 0;
    virtual void set_options(const PictureOptions &options) = 0;
    // texels: 256 x 256 RGBA8, as texture_decode marks alpha. The backend keeps
    // its mip chain too, for when mipmaps are on.
    virtual void upload_layer(u8 layer, const Image &texels) = 0;

    // A game update's geometry, drawn by every present until the next upload.
    virtual void upload_frame(std::span<const GpuVertex> vertices, std::span<const DrawRun> runs,
                              const FrameStyle &style, const DepthCue &cue) = 0;
    // Draws the uploaded frame from view, then the interface's frame
    // (verdite/ui_frame.h; null for none) over it, and presents. A window of size 0
    // (minimised) draws nothing.
    virtual void present(const FrameView &view, int window_width, int window_height, const verdite::ui::Frame *ui) = 0;
    // Copies the whole window as the next present shows it, the interface over the picture, for
    // take_window_copy: none until then, without a window, or if the window cannot be read.
    virtual void copy_next_present() {}
    virtual std::optional<Image> take_window_copy() { return std::nullopt; }
    // The next present's number, for the recorder and the timer below.
    virtual void note_next_present(const PresentNote &note) { static_cast<void>(note); }
    // The timed presents' GPU times that came in since the last call.
    virtual std::vector<PassTimes> take_pass_times() { return {}; }
    // How long it waited for the GPU and the display since the last call.
    virtual std::uint64_t take_waited_ns() { return 0; }
    // Keeps the last pictures the window showed (renderer_record_pictures, and those after it).
    virtual void record_pictures(const PictureRecording &wanted) { static_cast<void>(wanted); }
    virtual std::vector<std::uint64_t> hold_recorded() { return {}; }
    virtual std::optional<Image> read_recorded(std::uint64_t number) {
        static_cast<void>(number);
        return std::nullopt;
    }
    virtual void resume_recording() {}
    // Draws the uploaded frame from view, presenting nothing.
    virtual void draw(const FrameView &view) = 0;
    // The game's picture as last drawn (renderer_capture).
    virtual std::optional<Image> capture() = 0;
    // Keeps that picture in slot (below kept_picture_count), for frames whose style names it.
    [[nodiscard]] virtual bool keep(u8 slot) = 0;
};

struct BackendStart {
    std::unique_ptr<RenderBackend> backend;   // null: error says why
    std::string error;
};
// Vulkan 1.1 core; the window must have been created with SDL_WINDOW_VULKAN.
// pipeline_cache_file keeps compiled pipelines between runs (empty: not kept),
// as some drivers compile slowly. Validation layers with KF_VK_VALIDATION=1.
BackendStart make_vulkan_backend(SDL_Window *window, const std::filesystem::path &pipeline_cache_file);
// Keeps nothing, draws nothing.
std::unique_ptr<RenderBackend> make_null_backend();
} // namespace kf

#endif // KF_RENDERER_BACKEND_H
