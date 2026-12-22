#ifndef KF_RENDERER_RENDERER_H
#define KF_RENDERER_RENDERER_H

#include <kf/platform/types.h>
#include <kf/renderer/textures.h>

#include <array>
#include <cstddef>
#include <vector>

namespace kf {
inline constexpr int vram_width = 1024;
inline constexpr int vram_height = 512;

using TextureId = u32;
struct Image {
    u32 width, height;
    std::vector<u8> rgba;
};
// Positions are frame-buffer pixels after the drawing offset is applied.
struct Vertex {
    float x, y, u, v;
    float r, g, b, a;
};
// Values are shared with the pixel shader's blend-mode uniform.
enum class BlendMode : u8 { opaque = 0, average = 1, add = 2, subtract = 3, add_quarter = 4 };
enum class FaceShape : u8 { Triangle = 3, Quad = 4 };
enum class SurfaceKind : u8 { Solid, Texture };
enum class FaceShading : u8 { Flat, Gouraud };
enum class TextureColorMode : u8 { Modulated, Raw };
struct FaceMaterial {
    SurfaceKind kind;
    TextureSource source;
    BlendMode blend;
    TextureColorMode color_mode = TextureColorMode::Modulated;
};
struct DrawFace {
    std::array<Vertex, 4> vertices;
    FaceShape shape;
    FaceMaterial material;
    FaceShading shading = FaceShading::Flat;
};
// Inclusive-exclusive frame-buffer rectangle that drawing may modify.
struct DrawArea {
    int x, y, width, height;
    bool dither;
};
struct DisplayArea {
    int x, y, width, height;
};
// The renderer owns one frame-buffer-sized color target, scale times the
// frame buffer's 1024x512 in each direction: drawing is at the higher
// resolution while every coordinate the game passes stays a frame-buffer
// pixel. Texture decoding reads the CPU texel mirror in TextureStore, which
// image transfers keep current.
inline constexpr int renderer_max_scale = 8;
// Widescreen: margin console columns are added left and right of the frame
// buffer in the target. A draw or clear whose area is the display buffer's
// reaches into them, and the display is presented with them, so the 320
// original columns sit in the middle of a wider picture.
inline constexpr int renderer_max_margin = 160;
struct Renderer {
    int scale;
    int margin;
    // True colour: shading and blending at 8 bits a channel, no dither, where
    // the console rounds every pixel to 5 bits.
    bool true_color;
    u32 program, vao, buffer, framebuffer, color_texture, blend_framebuffer, blend_texture;
    // Frame-buffer-sized (scale 1): image transfers in and out pass through it.
    u32 staging_framebuffer, staging_texture;
    // Display buffers drawn or cleared with their margins and not since covered
    // by an image upload: only these are presented with margins, others with
    // black ones (a 2D screen uploaded as a picture).
    std::vector<DisplayArea> widened_buffers;
    TextureId white_texture;
    TextureStore textures;
    DisplayArea display;
};
// scale is 1 (the console's resolution) to renderer_max_scale; margin 0 (4:3)
// to renderer_max_margin.
bool renderer_init(Renderer *renderer, int scale, int margin, char *error, std::size_t error_size);
// Changes the scale and the margin, between frames: the frame buffer's picture
// is carried over. False, with nothing changed, when the targets cannot be made.
bool renderer_set_target(Renderer *renderer, int scale, int margin);
void renderer_set_true_color(Renderer *renderer, bool true_color);
void renderer_release(Renderer *renderer);
TextureId renderer_upload(const Image *image);
void renderer_delete_texture(TextureId texture);
// Draws whole faces in submission order; the caller resolves ordering.
bool renderer_draw_faces(Renderer *renderer, const DrawFace *faces, std::size_t count, const DrawArea &area);
void renderer_fill(Renderer *renderer, int x, int y, int width, int height, u8 red, u8 green, u8 blue);
// 15-bit frame-buffer words, row-major, with the semi-transparency bit in bit 15.
void renderer_write_vram(Renderer *renderer, int x, int y, int width, int height, const u16 *words);
void renderer_read_vram(Renderer *renderer, int x, int y, int width, int height, u16 *words);
// MoveImage: copies a frame-buffer rectangle to (x, y) at the target's resolution.
void renderer_move_vram(Renderer *renderer, int x, int y, int width, int height, int to_x, int to_y);
void renderer_set_display(Renderer *renderer, DisplayArea display);
// The display area as drawn, with its margins, at the target's resolution, top
// row first (RGBA).
Image renderer_read_display(const Renderer *renderer);
void renderer_present(const Renderer *renderer, int width, int height);
} // namespace kf

#endif // KF_RENDERER_RENDERER_H
