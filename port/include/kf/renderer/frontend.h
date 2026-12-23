#ifndef KF_RENDERER_FRONTEND_H
#define KF_RENDERER_FRONTEND_H
// The renderer frontend: takes each game update's faces, in the game's terms
// (DrawFace, FrameStyle), and turns them into batched draws for a backend
// (backend.h). The game and the host call only this; no backend name appears
// outside renderer_start's caller.
//
// A game update's faces are sorted, batched and uploaded once. Every displayed
// frame then redraws them from a camera between the last two updates, in the
// vertex shader, so frame smoothing costs nothing on the CPU.
#include <kf/psx/sdk.h>
#include <kf/renderer/constants.h>
#include <kf/renderer/faces.h>
#include <kf/renderer/projection.h>
#include <kf/renderer/textures.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <variant>
#include <vector>

namespace verdite::ui { struct Frame; }

namespace kf {
class RenderBackend;

// Sharp: nearest texels, evenly sized at any magnification.
enum class TextureFilter : u8 { Nearest, Bilinear, ThreePoint, Sharp };

// Verdite's ambient occlusion tiers: where the occlusion is measured, and with
// how many samples.
//   Low:    the game's own pixels, 8 samples
//   Medium: 2 x 2 per game pixel, 16 samples
//   High:   the target's scale, 16 samples
enum class OcclusionQuality : u8 { Low, Medium, High };

// Where the game's depth cue (its fog) is measured.
//   Corners:  at each corner, colours blended across the face: the PS1's
//   Depth:    at each pixel, from its camera depth, as the game measures a corner
//   Distance: at each pixel, from its distance to the eye, so it does not
//             shift as the view turns
// Per pixel, each face keeps the strength the game cued it with.
enum class FogMode : u8 { Corners, Depth, Distance };

// What the picture is drawn through on its way to the window. The CRT and LCD
// shaders work on the game's own grid (its columns by 240 lines), whatever the
// resolution it was drawn at.
//   None:          scaled as it is: nearest at whole multiples, smoothed otherwise
//   Scanlines:     dark gaps between the game's lines
//   Crt:           Timothy Lottes' CRT shader: soft scanlines and an aperture grille
//   CrtCurved:     the same on a curved tube, through a shadow mask
//   SharpBilinear: square pixels at any size, blended only where two meet
//   Lcd:           a handheld's LCD, a faint grid between the game's pixels
//   CrtHyllian:    Hyllian's CRT shader (MIT), set up by HyllianOptions
enum class ScreenShader : u8 { None, Scanlines, Crt, CrtCurved, SharpBilinear, Lcd, CrtHyllian };
inline constexpr std::size_t screen_shader_count = 7;

// The phosphors Hyllian's CRT draws, in window pixels: the plain ones suit a
// 1080p screen, the 4K ones are drawn larger so they still show at 2160p.
//   Aperture: vertical stripes (Trinitron);  Slot: stripes in staggered slots;
//   Dot: a delta of dots;  Shadow: a television's shadow mask, compressed
enum class CrtMask : u8 { None, Aperture, Aperture4k, Slot, Slot4k, Dot, Dot4k, Shadow };
inline constexpr std::size_t crt_mask_count = 8;

struct HyllianOptions {
    CrtMask mask = CrtMask::Aperture;
    bool curvature = false;
    float scanlines = 0.72f;    // how dark the gaps between lines are, 0..1 (Hyllian's default)
    float brightness = 1.0f;    // light added back for what the mask takes, 1..2
};

struct PictureOptions {
    bool true_color = false;      // 24-bit shading and blending, no dither
    bool subpixel = false;        // projected positions keep their fractions
    bool depth_buffer = false;    // per-pixel occlusion for world faces
    TextureFilter texture_filter = TextureFilter::Nearest;
    bool mipmaps = false;
    bool smoothing = false;       // frames drawn between game updates
    int supersample = 1;          // N x N pixels per output pixel
    bool pixel_lighting = false;  // the game's own lights per pixel, from each corner's normal
    float ambient_occlusion = 0.0f;   // strength, 1: Verdite's judged look (0: off)
    OcclusionQuality occlusion_quality = OcclusionQuality::Medium;
    FogMode fog = FogMode::Corners;
    int anisotropy = 1;           // samples along a slanted texture's long axis (1: none);
                                  // mipmapped nearest or bilinear filtering only
    bool waves = false;           // ripples on the faces that are water (DrawFace::water)
    bool reflections = false;     // level water at GameFrame::mirror_height mirrors the world
    bool murk = false;            // the deeper level water is, the less is seen through it
    // Camera depth (world units) past which world faces are drawn the game's
    // way: nearest texels, no ambient occlusion, fog at the corners. 0: nowhere.
    float enhanced_depth = 0;
    // Presentation
    bool vsync = false;           // off: frames are shown as soon as they are drawn
    ScreenShader screen_shader = ScreenShader::None;
    HyllianOptions hyllian;
};

// A colour in the game's units, 0..255.
struct LightColor {
    int r, g, b;
};

// Where a game update saw the world from.
struct CameraPose {
    VECTOR position;              // world units
    SVECTOR rotation;             // the game's angles, 4096 to a turn
    MATRIX view;                  // the rotation it made of them, world to camera
    Projection projection;
};

// How one part of an update's picture moved since the update before
// (VertexCarry, the game's own transforms), so a smoothed frame can show it in
// between. GpuVertex::part n is GameFrame::parts[n - 1].
//
// A model drawn in the world: its model-to-world transform at both updates,
// row-major 3 x 4 (world units). In between, its rotation turns, its scale and
// position blend, and each posed vertex blends along its own way back.
struct ModelMove {
    std::array<float, 12> before, now;
};
// The compass needle, drawn in screen space: it turns about its pivot (screen
// pixels) by the yaw the shown view has turned from the update, so it points
// where the view shown faces.
struct DialTurn {
    float pivot_x, pivot_y;
};
// The sky, drawn about the camera: it turns with the view and stays at its distance.
// Its vertices' model space is the update's camera space.
struct Backdrop {};
using PartMove = std::variant<ModelMove, DialTurn, Backdrop>;

// How the game bends the geometry library's depth cue (0..4096) into its fog
// (tmd_project_vertices_with_fog).
enum class FogCurve : u8 {
    none,
    bent,    // steeper past 2800
    shifted, // nothing up to 800, then twice as steep
};
[[nodiscard]] constexpr int fog_cue(FogCurve curve, int cue) {
    switch (curve) {
    case FogCurve::none: return 0;
    case FogCurve::bent: return cue >= 2800 ? cue + (cue - 2800) * 2 : cue;
    case FogCurve::shifted: return cue > 800 ? (cue - 800) * 2 : 0;
    }
    return 0;
}
// The library's cue at depth z is (16 H slope / z + 5120) / 4096, held to 0..1.
struct Fog {
    FogCurve curve = FogCurve::none;
    float slope = 0;
};

// How the game lit and fogged a run of faces.
struct LightSet {
    MATRIX lights;                // model-space normal to the three light dots, 4096 = 1
    MATRIX color_matrix;          // the dots to colour, 4096 = 1
    LightColor ambient;           // the game's back colour, 0..255
    MATRIX model;                 // model to the update's camera
    Fog fog;                      // toward black
    // A map tile's: the sets of the tiles around it, this one's own index + 1 in the middle, 0
    // where there is none; x along a row and z down, both in the tile's model space. Colour,
    // ambient and fog blend from tile centre to tile centre. All 0: not blended.
    std::array<u16, 9> around{};
};
inline constexpr float map_tile_side = 2048; // world units

// A light in the world besides the game's own, fading to nothing at its radius. It adds to what the
// game lit, per pixel only: 1 adds a face's own tint once.
struct PointLight {
    std::array<float, 3> place;   // world units
    std::array<float, 3> back;    // the way back to where it was at the update before
    float radius;
    std::array<float, 3> color, color_before; // at this update, and the one before
};
inline constexpr std::size_t most_point_lights = 6;

// The time the water's waves run by.
struct WaterTime {
    float seconds = 0;
    float since_update = 0; // of them since the update before
};

// One game update's picture, as the game built it: faces in the order they are
// drawn, the farthest first.
struct GameFrame {
    std::span<const DrawFace> faces;
    FrameStyle style;
    TextureWords textures;             // video memory as the faces were drawn from it
    std::optional<CameraPose> camera;   // none: a 2D frame (menus, the opening), never smoothed
    std::span<const PartMove> parts;   // what moved since the update before
    std::span<const LightSet> light_sets;   // [n - 1]: DrawFace::light_set n
    // The look input this update added to camera->rotation (angle units), so a
    // smoothed view keeps showing it while blending towards this update.
    SVECTOR look_applied{};
    WaterTime water;
    // The height at rest, in the world (down is more), of the water that mirrors; none: none does.
    std::optional<float> mirror_height;
    std::span<const PointLight> point_lights; // at most most_point_lights
};

// Run every few milliseconds while a backend waits for the GPU or the display, so work that must
// not stall (the host's sound) goes on through a long wait.
using WaitTick = void (*)();

// Takes the backend for the rest of the run. False if it cannot draw at all.
[[nodiscard]] bool renderer_start(std::unique_ptr<RenderBackend> backend);
// What every backend runs while it waits for the GPU or the display (WaitTick), from now on.
void renderer_set_wait_tick(WaitTick tick);
void renderer_stop();
// The backend's name and the GPU it draws with, one line ("Vulkan: <GPU> ..."); "none" before a start.
std::string renderer_description();

void renderer_set_options(const PictureOptions &options);
// The target is logical_width x 240 logical pixels (the original 320 columns
// centred, widescreen columns either side), each drawn as scale x scale.
// False, and the old target kept, if logical_width < 320 or scale < 1.
[[nodiscard]] bool renderer_set_target(int logical_width, int scale);
int renderer_extra_columns();

// The texture store the game uploads into. A changed page or palette is
// decoded again the next time a face uses it.
TextureStore &renderer_textures();
// A finished game update, received at at_ns (host_clock_ns). Replaces the
// frame every present draws: a smoothed world update from the first present
// after it is batched, on the renderer's own thread, so the frames shown
// meanwhile keep their rhythm; any other before this returns. Faces that are
// not a triangle or quad are dropped.
void renderer_submit(const GameFrame &frame, std::uint64_t at_ns);
// Draws the last submitted frame as seen at now_ns, then the interface (null:
// none), and presents it to a window of the given size. When smoothing,
// positions blend between the last two updates while the view turns by
// pending_look (angle units), the look input the game has not consumed yet,
// so looking has no update of lag.
void renderer_present(std::uint64_t now_ns, const SVECTOR &pending_look,
                      int window_width, int window_height, const verdite::ui::Frame *ui);
// Draws the submitted frame now, as the game drew it, showing nothing: for
// renderer_capture and renderer_keep_picture before it is presented.
void renderer_draw();
// The picture as last drawn, RGBA8 with the top row first, at the target's
// size: no letterbox and no overlay, so it can be compared pixel for pixel with
// another build (KF_CAPTURE). None if the backend cannot read back.
std::optional<Image> renderer_capture();
// The whole window as the next renderer_present shows it, the interface over the picture and the
// letterbox with it: asked for before the present, taken after it. None without a window.
void renderer_copy_next_present();
std::optional<Image> renderer_take_window_copy();

// A present's number, the caller's own and always upwards: what its GPU times
// and its recorded picture are told apart by.
struct PresentNote {
    std::uint64_t number = 0;
    bool time_passes = false;
};
void renderer_note_next_present(const PresentNote &note);

// The passes of a frame on the GPU, in order.
enum class GpuPass : u8 { surfaces, occlusion, mirror, world, picture, interface, recorder, count };
struct PassTimes {
    std::uint64_t number = 0; // PresentNote's
    std::array<std::uint64_t, static_cast<std::size_t>(GpuPass::count)> ns{};
};
// The times that came in since the last call, some presents after their own. None
// from a GPU that keeps no time.
std::vector<PassTimes> renderer_take_pass_times();
// How long the renderer waited for the GPU and the display since the last call.
std::uint64_t renderer_take_waited_ns();

// The last pictures the window showed, the interface over them, kept small on the
// GPU for the flash recorder.
struct PictureRecording {
    float seconds = 0; // 0: none, and no memory taken
    int pictures_per_second = 60;
    bool operator==(const PictureRecording &) const = default;
};
void renderer_record_pictures(const PictureRecording &wanted);
// Stops recording, keeping what is there: the pictures' numbers, oldest first.
// They are read one at a time, waiting for the GPU, until recording goes on.
std::vector<std::uint64_t> renderer_hold_recorded();
std::optional<Image> renderer_read_recorded(std::uint64_t number);
void renderer_resume_recording();
// Keeps the picture as last drawn, to be drawn under a later frame
// (FrameStyle::kept). Kept until as many more as there are slots are. None if it cannot be.
std::optional<u8> renderer_keep_picture();
// Keeps it in place of the one kept in slot. False if it cannot be: that one stays.
[[nodiscard]] bool renderer_replace_kept(u8 slot);
} // namespace kf

#endif // KF_RENDERER_FRONTEND_H
