#include "runtime.h"

#include "display_picture.h"

#include <kf/platform/host.h>
#include <kf/psx/drawing.h>
#include <kf/psx/sdk.h>
#include <kf/renderer/constants.h>
#include <kf/renderer/frontend.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

// Graphics library calls. Ordering tables are walked synchronously by DrawOTag;
// each packet becomes a native face in the list of the display buffer it is drawn
// in (display_picture.h). Showing a buffer hands its list to the renderer. Tag links hold runtime handles instead of addresses.

namespace kf::psx {
namespace {
constexpr u32 tag_terminator = 0xffffff;
constexpr u32 tag_address_mask = 0xffffff;
constexpr std::size_t maximum_packets_per_table = 1u << 20;

// A copy of a display buffer the game holds: the words it was handed, or the
// place in video memory it was moved to, and the picture the renderer kept.
struct ScreenCopy {
    std::vector<u16> words;
    std::optional<TextureArea> moved_to;
    u8 kept;
};

struct GpuState {
    DRAWENV draw;
    DISPENV display;
    u16 draw_mode_tpage;
    bool display_changed;
    std::vector<void *> handles;
    std::unordered_map<void *, u32> handle_of;
    std::array<DisplayPicture, 2> buffers{DisplayPicture{0, 0}, DisplayPicture{0, display_buffer_height}};
    DisplayPicture *drawn = &buffers[0]; // where the draw environment points; null: at neither
    DisplayPicture *shown = &buffers[0];
    std::uint64_t submitted = ~std::uint64_t{0}; // shown's version when the renderer last took it
    std::vector<ScreenCopy> copies; // the latest last
    const u8 *tim_cursor;
    DrawingOptions options;
};
GpuState gpu;

u32 handle_for(void *address) {
    const auto found = gpu.handle_of.find(address);
    if (found != gpu.handle_of.end())
        return found->second;
    const auto handle = static_cast<u32>(gpu.handles.size());
    if (handle >= tag_terminator)
        host_fail("Too many distinct ordering-table packets.");
    gpu.handles.push_back(address);
    gpu.handle_of.emplace(address, handle);
    return handle;
}

u32 &tag_word(void *packet) { return *static_cast<u32 *>(packet); }
void set_link(void *packet, u32 handle) { tag_word(packet) = (tag_word(packet) & ~tag_address_mask) | handle; }

int signed11(u32 value) { return static_cast<int>(value << 21) >> 21; }

BlendMode blend_from_tpage(u16 tpage) {
    switch ((tpage >> 5) & 3) {
    case 0: return BlendMode::average;
    case 1: return BlendMode::add;
    case 2: return BlendMode::subtract;
    default: return BlendMode::add_quarter;
    }
}

// The buffer a display or drawing rectangle is, by its first pixel.
DisplayPicture *buffer_at(const RECT &rect) {
    for (DisplayPicture &buffer : gpu.buffers)
        if (rect.x == buffer.area().x && rect.y == buffer.area().y)
            return &buffer;
    warn_once("drawing or display rectangles that are neither buffer");
    return nullptr;
}

void draw_face(const DrawFace &face) {
    if (gpu.drawn)
        gpu.drawn->draw(face);
}

// Hands picture's list to the renderer, as received now.
void submit(const DisplayPicture &picture) {
    const std::vector<DrawFace> faces = picture.faces();
    GameFrame frame;
    frame.faces = faces;
    frame.style = picture.style();
    frame.textures = picture.textures().value_or(renderer_textures().snapshot());
    const Scene &scene = picture.scene();
    frame.camera = scene.camera;
    frame.parts = scene.parts;
    frame.light_sets = scene.light_sets;
    renderer_submit(frame, host_clock_ns());
}

// The picture drawn now and kept by the renderer; what is shown goes back to it at the next present.
std::optional<u8> keep(const DisplayPicture &picture) {
    submit(picture);
    renderer_draw();
    gpu.submitted = ~std::uint64_t{0};
    const std::optional<u8> kept = renderer_keep_picture();
    if (kept) // the slot's copy before is gone
        std::erase_if(gpu.copies, [&](const ScreenCopy &copy) { return copy.kept == *kept; });
    return kept;
}

// The buffer's original pixels out of the picture last drawn, a sample each.
std::vector<u16> captured_words(int width) {
    std::vector<u16> words(static_cast<std::size_t>(width) * display_buffer_height);
    const std::optional<Image> image = renderer_capture();
    if (!image || image->height < render_height)
        return words;
    const u32 scale = image->height / render_height;
    const u32 margin = image->width / 2 - render_width / 2 * scale;
    constexpr u16 semitransparent = 0x8000; // no colour is the word of zero, which would not be drawn
    std::size_t next = 0;
    for (u32 y = 0; y < u32{display_buffer_height}; ++y) {
        for (u32 x = 0; x < static_cast<u32>(width); ++x) {
            const u32 column = margin + (2 * x + 1) * render_width * scale / (2 * static_cast<u32>(width));
            const u8 *pixel = &image->rgba[(std::size_t{y * scale + scale / 2} * image->width + column) * 4];
            words[next++] = static_cast<u16>(semitransparent | pixel[0] >> 3 | (pixel[1] >> 3) << 5 | (pixel[2] >> 3) << 10);
        }
    }
    return words;
}

// A copy of a buffer drawn back as a texture, dimmed (GAME's fade behind a full-screen
// image): the kept picture at once, with black over it for the dimming. Its later
// pieces are part of the same. True when source was such a copy.
bool draw_screen_copy(const DrawFace &face, bool raw) {
    if (face.material.kind != SurfaceKind::Texture || face.material.source.format != TextureFormat::Direct16)
        return false;
    const TextureSource &source = face.material.source;
    for (const ScreenCopy &copy : gpu.copies) {
        if (!copy.moved_to || !texture_reads(source, *copy.moved_to))
            continue;
        if (source.x != copy.moved_to->x || !gpu.drawn)
            return true;
        gpu.drawn->put_kept(copy.kept);
        const float shade = raw ? 1.0f : std::min(face.vertices[0].r, 1.0f);
        DrawFace cover{};
        cover.shape = FaceShape::Quad;
        cover.keep = static_cast<u8>(std::lround((1 - shade) * color8_scale));
        const int margin = renderer_extra_columns();
        for (std::size_t i = 0; i < cover.vertices.size(); ++i) {
            cover.vertices[i].x = static_cast<float>((i & 1) != 0 ? render_width + margin : -margin);
            cover.vertices[i].y = (i & 2) != 0 ? render_height : 0;
        }
        if (cover.keep != 0)
            draw_face(cover);
        return true;
    }
    return false;
}

// Video memory in area is written: a copy that was there is gone.
void forget_copies_at(const TextureArea &area) {
    std::erase_if(gpu.copies, [&](const ScreenCopy &copy) { return copy.moved_to && areas_overlap(*copy.moved_to, area); });
}

void write_words(const TextureArea &area, std::span<const u16> words) {
    forget_copies_at(area);
    renderer_textures().write(area, words);
}

void fill(const TextureArea &area, std::array<u8, 3> color) {
    if (area.width <= 0 || area.height <= 0)
        return;
    // The buffers' own words are read by nothing but an upload, which writes them first.
    const TextureArea &last = gpu.buffers[1].area();
    if (area.x + area.width > last.width || area.y + area.height > last.y + last.height) {
        const auto word = static_cast<u16>(color[0] >> 3 | (color[1] >> 3) << 5 | (color[2] >> 3) << 10);
        write_words(area,
                    std::vector<u16>(static_cast<std::size_t>(area.width) * static_cast<std::size_t>(area.height), word));
    }
    for (DisplayPicture &buffer : gpu.buffers)
        if (const auto part = buffer.part_of(area))
            buffer.fill(*part, color);
}

struct PacketReader {
    const u32 *words;
    unsigned index;
    u32 next() { return words[index++]; }
};

void set_position(Vertex &vertex, u32 word) {
    vertex.x = static_cast<float>(signed11(word) + gpu.draw.ofs[0] - gpu.draw.clip.x);
    vertex.y = static_cast<float>(signed11(word >> 16) + gpu.draw.ofs[1] - gpu.draw.clip.y);
}

void set_color(Vertex &vertex, u32 word, bool textured) {
    const float scale = textured ? 128.0f : 255.0f;
    vertex.r = static_cast<float>(word & 0xff) / scale;
    vertex.g = static_cast<float>((word >> 8) & 0xff) / scale;
    vertex.b = static_cast<float>((word >> 16) & 0xff) / scale;
    vertex.a = 1.0f;
}

void set_uv(Vertex &vertex, u32 word) {
    vertex.u = static_cast<float>(word & 0xff) / 256.0f;
    vertex.v = static_cast<float>((word >> 8) & 0xff) / 256.0f;
}

// packet's face as GAME placed it in the world, if it told. colors: where each corner's colour is.
void draw_polygon(const DrawFace &face, const void *packet, const std::array<const void *, 4> &colors) {
    const SceneFace *scene = scene_recorder().face_of(packet);
    if (!scene) {
        draw_face(face);
        return;
    }
    if (scene->hidden)
        return;
    std::array<const SceneLight *, 4> lights{};
    std::ranges::transform(colors, lights.begin(), [](const void *color) { return scene_recorder().light_of(color); });
    draw_face(placed_face(face, *scene, lights, {gpu.options.perspective, gpu.options.subpixel}));
}

void submit_polygon(const void *packet, const u32 *words) {
    PacketReader reader{words, 0};
    const u32 first = reader.next();
    const u8 code = static_cast<u8>(first >> 24);
    const bool gouraud = code & 0x10, quad = code & 0x08, textured = code & 0x04;
    const bool semi = code & 0x02, raw = code & 0x01;
    const int count = quad ? 4 : 3;
    DrawFace face{};
    face.shape = quad ? FaceShape::Quad : FaceShape::Triangle;
    face.shading = gouraud ? FaceShading::Gouraud : FaceShading::Flat;
    u16 clut = 0, tpage = gpu.draw_mode_tpage;
    std::array<const void *, 4> colors{};
    for (int i = 0; i < count; ++i) {
        auto &vertex = face.vertices[i];
        colors[static_cast<std::size_t>(i)] = i == 0 || !gouraud ? words : words + reader.index;
        set_color(vertex, (i == 0 || !gouraud) ? first : reader.next(), textured);
        set_position(vertex, reader.next());
        if (textured) {
            const u32 word = reader.next();
            set_uv(vertex, word);
            if (i == 0)
                clut = static_cast<u16>(word >> 16);
            if (i == 1)
                tpage = static_cast<u16>(word >> 16);
        }
    }
    if (textured)
        gpu.draw_mode_tpage = tpage;
    face.material.kind = textured ? SurfaceKind::Texture : SurfaceKind::Solid;
    face.material.source = texture_source_from_selectors(tpage, clut);
    face.material.blend = semi ? blend_from_tpage(textured ? tpage : gpu.draw_mode_tpage) : BlendMode::opaque;
    face.material.color_mode = raw ? TextureColorMode::Raw : TextureColorMode::Modulated;
    face.dithered = gpu.draw.dtd != 0 && gpu.options.dither;
    if (!draw_screen_copy(face, raw))
        draw_polygon(face, packet, colors);
}

void submit_rectangle(const u32 *words) {
    PacketReader reader{words, 0};
    const u32 first = reader.next();
    const u8 code = static_cast<u8>(first >> 24);
    const bool textured = code & 0x04, semi = code & 0x02, raw = code & 0x01;
    const u32 position = reader.next();
    u32 uv = 0;
    if (textured)
        uv = reader.next();
    int width = 1, height = 1;
    switch ((code >> 3) & 3) {
    case 0: {
        const u32 size = reader.next();
        width = size & 0xffff;
        height = size >> 16;
        break;
    }
    case 1: width = height = 1; break;
    case 2: width = height = 8; break;
    default: width = height = 16; break;
    }
    DrawFace face{};
    face.shape = FaceShape::Quad;
    const int x = signed11(position) + gpu.draw.ofs[0] - gpu.draw.clip.x;
    const int y = signed11(position >> 16) + gpu.draw.ofs[1] - gpu.draw.clip.y;
    const int u = uv & 0xff, v = (uv >> 8) & 0xff;
    for (int i = 0; i < 4; ++i) {
        auto &vertex = face.vertices[i];
        const int dx = (i & 1) ? width : 0, dy = (i & 2) ? height : 0;
        vertex.x = static_cast<float>(x + dx);
        vertex.y = static_cast<float>(y + dy);
        vertex.u = static_cast<float>(u + dx) / 256.0f;
        vertex.v = static_cast<float>(v + dy) / 256.0f;
        set_color(vertex, first, textured);
    }
    face.material.kind = textured ? SurfaceKind::Texture : SurfaceKind::Solid;
    face.material.source = texture_source_from_selectors(gpu.draw_mode_tpage, static_cast<u16>(uv >> 16));
    face.material.blend = semi ? blend_from_tpage(gpu.draw_mode_tpage) : BlendMode::opaque;
    face.material.color_mode = raw ? TextureColorMode::Raw : TextureColorMode::Modulated;
    face.dithered = gpu.draw.dtd != 0 && gpu.options.dither;
    if (!draw_screen_copy(face, raw))
        draw_face(face);
}

void submit_environment(u32 word) {
    switch (word >> 24) {
    case 0xe1:
        gpu.draw_mode_tpage = static_cast<u16>(word & 0x1ff);
        gpu.draw.dtd = (word >> 9) & 1;
        break;
    case 0xe3:
    case 0xe4:
    case 0xe5:
        warn_once("drawing-area packets");
        break;
    default:
        break;
    }
}

void submit_packet(void *packet) {
    const u32 length = tag_word(packet) >> 24;
    if (length == 0)
        return;
    const u32 *words = static_cast<const u32 *>(packet) + 1;
    for (u32 offset = 0; offset < length;) {
        const u8 code = static_cast<u8>(words[offset] >> 24);
        u32 size = 1;
        if (code >= 0x20 && code < 0x40) {
            const bool gouraud = code & 0x10, quad = code & 0x08, textured = code & 0x04;
            const u32 vertices = quad ? 4 : 3;
            size = 1 + vertices * (1 + (textured ? 1 : 0)) + (gouraud ? vertices - 1 : 0);
            if (offset + size <= length)
                submit_polygon(packet, words + offset);
        } else if (code >= 0x60 && code < 0x80) {
            const bool textured = code & 0x04;
            size = 2 + (textured ? 1 : 0) + (((code >> 3) & 3) == 0 ? 1 : 0);
            if (offset + size <= length)
                submit_rectangle(words + offset);
        } else if (code >= 0x40 && code < 0x60) {
            warn_once("line packets");
            return;
        } else if (code >= 0xe1 && code <= 0xe6) {
            submit_environment(words[offset]);
        } else if (code == 0x02) {
            const u32 position = words[offset + 1], size_word = words[offset + 2];
            fill({static_cast<int>(position & 0x3f0), static_cast<int>((position >> 16) & 0x1ff),
                  static_cast<int>(((size_word & 0x3ff) + 15) & ~15u), static_cast<int>((size_word >> 16) & 0x1ff)},
                 {static_cast<u8>(words[offset]), static_cast<u8>(words[offset] >> 8), static_cast<u8>(words[offset] >> 16)});
            size = 3;
        } else if (code != 0) {
            warn_once("unknown GPU packets");
            return;
        }
        offset += size;
    }
}
} // namespace

// KF_CAPTURE=DIRECTORY writes every KF_CAPTURE_INTERVAL-th (default 60th)
// presented display as a PPM image.
void capture_display() {
    static const char *directory = std::getenv("KF_CAPTURE");
    static const unsigned interval = [] {
        const char *value = std::getenv("KF_CAPTURE_INTERVAL");
        const int parsed = value ? std::atoi(value) : 0;
        return parsed > 0 ? static_cast<unsigned>(parsed) : 60u;
    }();
    static unsigned presented;
    if (!directory || presented++ % interval != 0)
        return;
    char path[512];
    std::snprintf(path, sizeof path, "%s/frame%05u.ppm", directory, presented / interval);
    host_write_picture(path);
}

namespace {
void present_shown() {
    if (gpu.shown->version() != gpu.submitted) {
        submit(*gpu.shown);
        gpu.submitted = gpu.shown->version();
    }
    host_present();
    capture_display();
}
} // namespace

void gpu_present() {
    if (!gpu.display_changed)
        present_shown();
    gpu.display_changed = false;
}
} // namespace kf::psx

using namespace kf;
using namespace kf::psx;

void kf::drawing_set_options(const DrawingOptions &options) {
    scene_recorder().set_enabled(options.in_world);
    gpu.options = options;
}

extern "C" {
int ResetGraph(int) {
    return 0;
}

int SetGraphDebug(int level) { return level; }
void SetDispMask(int) {}
int DrawSync(int) { return 0; }

DRAWENV *SetDefDrawEnv(DRAWENV *env, int x, int y, int w, int h) {
    std::memset(env, 0, sizeof *env);
    env->clip = {static_cast<short>(x), static_cast<short>(y), static_cast<short>(w), static_cast<short>(h)};
    env->ofs[0] = static_cast<short>(x);
    env->ofs[1] = static_cast<short>(y);
    env->tpage = static_cast<u_short>(getTPage(0, 0, 640, 0));
    env->dtd = 1;
    env->dfe = 1;
    return env;
}

DISPENV *SetDefDispEnv(DISPENV *env, int x, int y, int w, int h) {
    std::memset(env, 0, sizeof *env);
    env->disp = {static_cast<short>(x), static_cast<short>(y), static_cast<short>(w), static_cast<short>(h)};
    return env;
}

DRAWENV *PutDrawEnv(DRAWENV *env) {
    gpu.draw = *env;
    gpu.draw_mode_tpage = env->tpage;
    gpu.drawn = buffer_at(env->clip);
    if (gpu.drawn)
        gpu.drawn->set_width(env->clip.w);
    if (env->isbg)
        fill({env->clip.x, env->clip.y, env->clip.w, env->clip.h}, {env->r0, env->g0, env->b0});
    return env;
}

DISPENV *PutDispEnv(DISPENV *env) {
    gpu.display = *env;
    if (DisplayPicture *buffer = buffer_at(env->disp); buffer && buffer != gpu.shown) {
        gpu.shown = buffer;
        gpu.submitted = ~std::uint64_t{0};
    }
    gpu.shown->set_width(env->disp.w);
    present_shown();
    gpu.display_changed = true;
    return env;
}

u_int *ClearOTag(u_int *ot, int n) {
    for (int i = 0; i < n; ++i)
        ot[i] = i + 1 < n ? handle_for(&ot[i + 1]) : tag_terminator;
    return ot;
}

u_int *ClearOTagR(u_int *ot, int n) {
    for (int i = 0; i < n; ++i)
        ot[i] = i > 0 ? handle_for(&ot[i - 1]) : tag_terminator;
    return ot;
}

void AddPrim(void *ot, void *p) {
    set_link(p, tag_word(ot) & tag_address_mask);
    set_link(ot, handle_for(p));
}

void DrawOTag(u_int *p) {
    void *packet = p;
    for (std::size_t steps = 0; packet && steps < maximum_packets_per_table; ++steps) {
        submit_packet(packet);
        const u32 next = tag_word(packet) & tag_address_mask;
        if (next == tag_terminator)
            break;
        if (next >= gpu.handles.size())
            host_fail("Ordering table link does not name a registered packet.");
        packet = gpu.handles[next];
    }
    Scene scene = scene_recorder().finish();
    if (!gpu.drawn)
        return;
    gpu.drawn->set_scene(std::move(scene));
    gpu.drawn->set_textures(renderer_textures().snapshot());
}

int ClearImage(RECT *rect, u_char r, u_char g, u_char b) {
    fill({rect->x, rect->y, rect->w, rect->h}, {r, g, b});
    return 0;
}

int LoadImage(RECT *rect, u_int *p) {
    const TextureArea area = {rect->x, rect->y, rect->w, rect->h};
    if (area.width <= 0 || area.height <= 0)
        return 0;
    const std::span words(reinterpret_cast<const u16 *>(p),
                          static_cast<std::size_t>(area.width) * static_cast<std::size_t>(area.height));
    write_words(area, words);
    for (DisplayPicture &buffer : gpu.buffers) {
        const auto part = buffer.part_of(area);
        if (!part)
            continue;
        // The words of a copy of the screen put back: the picture itself, at the resolution it was drawn at.
        const auto copy = std::ranges::find_if(
            gpu.copies, [&](const ScreenCopy &held) { return std::ranges::equal(held.words, words); });
        if (copy != gpu.copies.end() && part->width == buffer.width() && part->height == display_buffer_height)
            buffer.put_kept(copy->kept);
        else
            buffer.upload(*part);
    }
    return 0;
}

int StoreImage(RECT *rect, u_int *p) {
    const TextureArea area = {rect->x, rect->y, rect->w, rect->h};
    if (area.width <= 0 || area.height <= 0)
        return 0;
    std::vector<u16> words = renderer_textures().read(area);
    for (const DisplayPicture &buffer : gpu.buffers) {
        const auto part = buffer.part_of(area);
        if (!part)
            continue;
        if (part->width != buffer.width() || part->height != display_buffer_height || part->width != area.width) {
            warn_once("copies of a part of the screen");
            continue;
        }
        const std::optional<u8> kept = keep(buffer);
        words = captured_words(buffer.width());
        if (kept)
            gpu.copies.push_back({words, std::nullopt, *kept});
    }
    std::memcpy(p, words.data(), words.size() * sizeof(u16));
    return 0;
}

int MoveImage(RECT *rect, int x, int y) {
    const TextureArea from = {rect->x, rect->y, rect->w, rect->h};
    if (from.width <= 0 || from.height <= 0)
        return 0;
    const TextureArea to = {x, y, from.width, from.height};
    std::vector<u16> words = renderer_textures().read(from);
    std::optional<u8> kept;
    for (const DisplayPicture &buffer : gpu.buffers) {
        const auto part = buffer.part_of(from);
        if (!part || part->width != buffer.width() || part->height != display_buffer_height || part->width != from.width)
            continue;
        kept = keep(buffer);
        words = captured_words(buffer.width());
    }
    write_words(to, words);
    if (kept)
        gpu.copies.push_back({{}, to, *kept});
    for (DisplayPicture &buffer : gpu.buffers)
        if (const auto part = buffer.part_of(to))
            buffer.upload(*part);
    return 0;
}

int OpenTIM(u_int *addr) {
    gpu.tim_cursor = reinterpret_cast<const u8 *>(addr);
    return 0;
}

// Reads the next TIM image at the cursor. Rectangles and pixels stay in place.
TIM_IMAGE *ReadTIM(TIM_IMAGE *timimg) {
    auto *words = reinterpret_cast<u_int *>(const_cast<u8 *>(gpu.tim_cursor));
    if (!words || (words[0] & 0xff) != 0x10)
        return nullptr;
    timimg->mode = words[1];
    auto *cursor = reinterpret_cast<u8 *>(words + 2);
    timimg->crect = nullptr;
    timimg->caddr = nullptr;
    if (timimg->mode & 8) {
        const u32 bytes = *reinterpret_cast<u32 *>(cursor);
        timimg->crect = reinterpret_cast<RECT *>(cursor + 4);
        timimg->caddr = reinterpret_cast<u_int *>(cursor + 12);
        cursor += bytes;
    }
    const u32 bytes = *reinterpret_cast<u32 *>(cursor);
    timimg->prect = reinterpret_cast<RECT *>(cursor + 4);
    timimg->paddr = reinterpret_cast<u_int *>(cursor + 12);
    gpu.tim_cursor = cursor + bytes;
    return timimg;
}

u_short GetTPage(int tp, int abr, int x, int y) {
    return static_cast<u_short>(getTPage(tp, abr, x, y));
}

u_short GetClut(int x, int y) {
    return static_cast<u_short>(getClut(x, y));
}

void SetPolyFT4(POLY_FT4 *p) {
    setPolyFT4(p);
}

void SetSemiTrans(void *p, int abe) {
    setSemiTrans(p, abe);
}
}
