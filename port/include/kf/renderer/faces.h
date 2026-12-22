#ifndef KF_RENDERER_FACES_H
#define KF_RENDERER_FACES_H
// What the game draws, as the renderer takes it: textured and plain triangles
// and quads in the console's pixels, with their place in the world where they
// have one.

#include <kf/renderer/textures.h>

#include <array>
#include <optional>

namespace kf {
struct Vertex {
    float x, y, u, v; // the picture's pixels; the page's width and height are 1
    float r, g, b, a;
    // Camera depth for perspective-correct interpolation; 0 draws the vertex the
    // original way (2D elements and orthographic geometry).
    float w = 0;
    // Camera-space position of world geometry, used to draw the update again from
    // another camera. cz = 0 marks vertices that stay where they are (2D, the HUD,
    // the held weapon).
    float cx = 0, cy = 0, cz = 0;
    // A model part's vertex in model space, and its way back to the update before:
    // model space for a model part, picture pixels (x, y) for the others.
    float lx = 0, ly = 0, lz = 0;
    float bx = 0, by = 0, bz = 0;
    // The colour before the game's fog, in the units of r, g, b
    // (DrawFace::fogged).
    float clear_r = 0, clear_g = 0, clear_b = 0;
    // The corner's normal in model space, as the model holds it (4096 = unit).
    // Read only when the face has a light set.
    float nx = 0, ny = 0, nz = 0;
};

// Camera-space depth where faces reaching behind the camera are clipped.
inline constexpr float render_near_depth = 32.0f;

// Values are shared with the pixel shader's blend-mode constants.
enum class BlendMode : u8 { opaque = 0, average = 1, add = 2, subtract = 3, add_quarter = 4 };
// The one a packed texture-page selector names, for see-through texels.
[[nodiscard]] constexpr BlendMode blend_from_page_selector(u16 tpage) {
    switch ((tpage >> 5) & 3) {
    case 0: return BlendMode::average;
    case 1: return BlendMode::add;
    case 2: return BlendMode::subtract;
    default: return BlendMode::add_quarter;
    }
}

// What is under a frame's faces: a colour, or a picture kept before
// (renderer_keep_picture), as the game puts a copy of the screen behind its menus.
struct FrameStyle {
    std::array<u8, 3> color{};
    std::optional<u8> kept;
};

enum class FaceShape : u8 { Triangle = 3, Quad = 4 };
enum class SurfaceKind : u8 { Solid, Texture };
enum class FaceShading : u8 { Flat, Gouraud };
enum class TextureColorMode : u8 { Modulated, Raw };
struct FaceMaterial {
    SurfaceKind kind;
    TextureSource source;
    BlendMode blend; // a textured face blends only its semi-transparent texels
    TextureColorMode color_mode = TextureColorMode::Modulated;
};

// A texture the game scrolls down between updates, wrapped: its texels in the page, and how many
// rows further down it is than at the update before, 0 while it stands. Between updates it is shown part of the way.
struct ScrollingTexture {
    u8 x, y;
    u16 width, height;
    u8 rows_moved;
};

// What a face is to the water. Values are shared with the shaders.
enum class WaterRole : u8 {
    none,      // the sky, what moves with the view, the picture's flat parts
    surface,   // moving water; scrolling is its texture
    reflected, // stands in the world: seen in the water, where that mirrors
};

// Quads are drawn as corners (0, 1, 2) and (1, 3, 2).
struct DrawFace {
    std::array<Vertex, 4> vertices;
    FaceShape shape;
    FaceMaterial material;
    FaceShading shading = FaceShading::Flat;
    bool dithered = true; // the console would, where it dithers at all
    // Hidden by nearer world faces, and hiding farther ones, with the depth buffer on. Off for
    // what the game draws behind everything (the sky), which stands nearer than it looks.
    bool depth_tested = true;
    // Drawn only where its corners go round as the game's front faces do on the screen.
    bool one_sided = false;
    // The part it was drawn as (GameFrame::parts index + 1, 0: none).
    u16 part = 0;
    // The game fogged this face's colours by its light set's fog. Off: they are drawn as given.
    bool fogged = false;
    // The light set the game lit this face with (0: lit at the corners only),
    // and the colour it lit.
    u16 light_set = 0;
    std::array<u8, 3> tint{};
    // How much of it is laid over what is behind it, 255 = all (drawn as the game
    // drew it). Below 255 its own translucency is set aside.
    u8 keep = 255;
    std::optional<ScrollingTexture> scrolling; // its material's texture is one
    WaterRole water = WaterRole::none;
};

} // namespace kf

#endif // KF_RENDERER_FACES_H
