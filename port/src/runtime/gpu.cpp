#include "card_packets.h"
#include "glowing_effects.h"
#include "machine_part.h"
#include "mirror_plane.h"
#include "scrolling_textures.h"
#include "runtime.h"
#include "state_memory.h"
#include "water.h"

#include "display_picture.h"

#include <kf/platform/shortcut_hooks.h>
#include <kf/platform/shortcuts.h>
#include <kf/platform/host.h>
#include <kf/platform/profiler.h>
#include <kf/psx/drawing.h>
#include <kf/psx/sdk.h>
#include <kf/renderer/constants.h>
#include <kf/renderer/frontend.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <span>
#include <type_traits>
#include <unordered_map>
#include <utility>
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
    bool of_world; // GAME can draw it again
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
    // The world's picture just drawn, shown before the game flips to it: the frames drawn between
    // updates are on their way to it.
    const DisplayPicture *ahead = nullptr;
    struct Submitted {
        const DisplayPicture *picture;
        std::uint64_t version;
    } submitted{}; // what the renderer has
    std::vector<ScreenCopy> copies; // the latest last
    const u8 *tim_cursor;
    DrawingOptions options;
    MirrorPlane mirror;
    std::optional<std::vector<std::byte>> world_geometry; // geometry_part's, as the world was last drawn
    bool look_changed = false; // since the world was last drawn
    bool redrawing = false;
    CardPackets cards; // of the picture being made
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
    frame.water = scene.water;
    frame.mirror_height = scene.mirror_height;
    frame.point_lights = scene.point_lights;
    host_submit(frame);
}

// The picture drawn now and kept by the renderer; what is shown goes back to it at the next present.
std::optional<u8> keep(const DisplayPicture &picture) {
    submit(picture);
    renderer_draw();
    gpu.submitted = {};
    const std::optional<u8> kept = renderer_keep_picture();
    if (kept) // the slot's copy before is gone
        std::erase_if(gpu.copies, [&](const ScreenCopy &copy) { return copy.kept == *kept; });
    return kept;
}

std::vector<std::byte> geometry_now() {
    verdite::ByteWriter out;
    static_cast<void>(geometry_part.capture(out)); // it never refuses
    return out.take();
}

void set_geometry(const std::vector<std::byte> &saved) {
    verdite::ByteReader in(saved);
    if (const auto put_back = geometry_part.read(in))
        put_back();
}

// The world behind the menu that is open, as the options now have it, in place of the copy of the
// screen the menu took. GAME draws it from where it stood, and is then as it was.
void redraw_behind_menu() {
    const auto copy = std::ranges::find_if(gpu.copies.rbegin(), gpu.copies.rend(),
                                           [](const ScreenCopy &held) { return !held.moved_to; });
    if (copy == gpu.copies.rend() || !copy->of_world || !gpu.world_geometry || !gpu.drawn)
        return;
    const MemoryCopy memory;
    const std::vector<std::byte> menu_geometry = geometry_now();
    const u32 water_pictures = water().pictures();
    const u16 menu_tpage = gpu.draw_mode_tpage;
    DisplayPicture world(gpu.drawn->area().x, gpu.drawn->area().y);
    world.fill({0, 0, world.width(), display_buffer_height}, {0, 0, 0});
    DisplayPicture *const menu_drawn = std::exchange(gpu.drawn, &world);

    gpu.redrawing = true;
    if (water_pictures > 0) // the water stands where it did: the picture about to begin moves it on
        water().set_pictures(water_pictures - 1);
    set_geometry(*gpu.world_geometry);
    kf_game_redraw_world();
    gpu.redrawing = false;

    gpu.drawn = menu_drawn;
    gpu.draw_mode_tpage = menu_tpage;
    water().set_pictures(water_pictures);
    set_geometry(menu_geometry);
    memory.put_back();
    submit(world);
    renderer_draw();
    gpu.submitted = {};
    if (!renderer_replace_kept(copy->kept))
        std::fprintf(stderr, "kf2: the world behind the menu keeps its look: it could not be drawn again\n");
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

// The texture GAME scrolls that the face shows, by the middle of what it shows.
std::optional<ScrollingTexture> scrolling_texture_of(const DrawFace &face) {
    if (face.material.kind != SurfaceKind::Texture)
        return std::nullopt;
    constexpr float page_texels = 256;
    const auto corners = static_cast<std::size_t>(face.shape);
    float u = 0, v = 0;
    for (const Vertex &corner : std::span(face.vertices).first(corners)) {
        u += corner.u;
        v += corner.v;
    }
    const float scale = page_texels / static_cast<float>(corners);
    return scrolling_textures().at(face.material.source, u * scale, v * scale);
}

// How high a point of camera's space is in the world (down is more).
float world_height(const CameraPose &camera, const std::array<float, 3> &point) {
    constexpr float unity = 4096;
    float along = 0;
    for (std::size_t axis = 0; axis < point.size(); ++axis)
        along += static_cast<float>(camera.view.m[axis][1]) * point[axis];
    return static_cast<float>(camera.position.vy) + along / unity;
}

// The water face, as it rests, for the plane the next picture mirrors in.
void add_to_mirror(const DrawFace &face, const SceneFace &scene, const CameraPose &camera) {
    std::array<float, 4> heights{};
    const std::span corners = std::span(scene.points).first(scene.corners);
    if (std::ranges::none_of(corners, [](const ScenePoint &corner) { return corner.camera[2] >= render_near_depth; }))
        return; // behind the eye
    std::ranges::transform(corners, heights.begin(), [&](const ScenePoint &corner) {
        return scene.tile ? static_cast<float>(scene.tile->in_world(corner.local)[1]) : world_height(camera, corner.camera);
    });
    gpu.mirror.add(face, std::span(heights).first(corners.size()));
}

void draw_packet_face(const DrawFace &face, const void *packet) {
    const CardPackets::Marked *card = gpu.cards.of(packet);
    if (!card) {
        draw_face(face);
        return;
    }
    const DrawFace looking = with_look(face, card->look);
    if (!card->inside) {
        draw_face(looking);
        return;
    }
    const float across = static_cast<float>(gpu.draw.ofs[0] - gpu.draw.clip.x);
    const float down = static_cast<float>(gpu.draw.ofs[1] - gpu.draw.clip.y);
    const CropBox &box = *card->inside;
    for (const DrawFace &part : cropped(looking, {box.left + across, box.top + down, box.right + across, box.bottom + down}))
        draw_face(part);
}

// packet's face as GAME placed it in the world, if it told. colors: where each corner's colour is.
void draw_polygon(const DrawFace &face, const void *packet, const std::array<const void *, 4> &colors) {
    const SceneFace *scene = scene_recorder().face_of(packet);
    if (!scene) {
        draw_packet_face(face, packet);
        return;
    }
    if (scene->hidden)
        return;
    std::array<const SceneLight *, 4> lights{};
    std::ranges::transform(colors, lights.begin(), [](const void *color) { return scene_recorder().light_of(color); });
    const SceneDetail detail = {gpu.options.perspective, gpu.options.subpixel};
    DrawFace placed = placed_face(face, *scene, lights, detail);
    const std::optional<CameraPose> &camera = scene_recorder().camera();
    if (gpu.options.tell_water && camera && water().shows(placed, *scene)) {
        placed.water = WaterRole::surface;
        if (gpu.options.reflections)
            add_to_mirror(placed, *scene, *camera);
        if (gpu.options.waves)
            water().swell(placed, *scene, *camera, detail);
    }
    draw_packet_face(placed, packet);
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
    face.material.blend = semi ? blend_from_page_selector(textured ? tpage : gpu.draw_mode_tpage) : BlendMode::opaque;
    face.material.color_mode = raw ? TextureColorMode::Raw : TextureColorMode::Modulated;
    face.scrolling = scrolling_texture_of(face);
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
    face.material.blend = semi ? blend_from_page_selector(gpu.draw_mode_tpage) : BlendMode::opaque;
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

namespace {
// Hands the picture to the renderer, unless it has it.
void show(const DisplayPicture &picture) {
    if (gpu.submitted.picture == &picture && gpu.submitted.version == picture.version())
        return;
    submit(picture);
    gpu.submitted = {&picture, picture.version()};
}

void present_shown() {
    show(gpu.ahead ? *gpu.ahead : *gpu.shown);
    host_present();
}
} // namespace

void gpu_present() {
    if (!gpu.display_changed)
        present_shown();
    gpu.display_changed = false;
}

// The drawing state. The packets are in GAME's memory, linked by handles into
// a table of their addresses, so the table is part of it. Handles of an older
// program's packets are kept as places that point nowhere.
namespace {
struct SavedDrawing {
    DRAWENV draw;
    DISPENV display;
    u16 draw_mode_tpage;
    u8 display_changed, unused;
};
static_assert(std::is_trivially_copyable_v<SavedDrawing>);

bool inside_frame_buffer(const RECT &rect) {
    return rect.x >= 0 && rect.y >= 0 && rect.w > 0 && rect.h > 0 && rect.x + rect.w <= texture_store_width &&
           rect.y + rect.h <= texture_store_height;
}

std::string capture_graphics(verdite::ByteWriter &out) {
    SavedDrawing drawing;
    std::memset(&drawing, 0, sizeof drawing); // its padding too: states of one moment compare
    drawing.draw = gpu.draw;
    drawing.display = gpu.display;
    drawing.draw_mode_tpage = gpu.draw_mode_tpage;
    drawing.display_changed = gpu.display_changed;
    out.value(drawing);
    std::vector<SavedAddress> handles;
    handles.reserve(gpu.handles.size());
    for (const void *packet : gpu.handles)
        handles.push_back(address_save(packet).value_or(SavedAddress{}));
    out.list(std::span<const SavedAddress>(handles));
    return "";
}

// Both buffers show what was on the screen until the program draws its own: a
// picture is never of two games, and frame smoothing starts from the loaded one.
void start_pictures_afresh() {
    const std::optional<u8> on_screen = keep(*gpu.shown);
    for (DisplayPicture &buffer : gpu.buffers) {
        const int width = buffer.width();
        buffer = DisplayPicture(buffer.area().x, buffer.area().y);
        buffer.set_width(width);
        if (on_screen)
            buffer.put_kept(*on_screen);
    }
    gpu.copies.clear(); // the loaded game's own words of one still draw it, a texture now
    scene_recorder().start_afresh();
    scrolling_textures().picture_done(); // what the game before had moved
    gpu.mirror = {};
    scene_recorder().mirror_at(std::nullopt);
    glowing_effects().forget();
}

std::function<void()> read_graphics(verdite::ByteReader &in) {
    const auto drawing = in.value<SavedDrawing>();
    const auto saved = in.list<SavedAddress>(tag_terminator);
    if (!drawing || !saved || !inside_frame_buffer(drawing->draw.clip) || !inside_frame_buffer(drawing->display.disp))
        return nullptr;
    std::vector<void *> handles;
    handles.reserve(saved->size());
    for (const SavedAddress &packet : *saved) {
        const auto address = address_load(packet, packet.kind == AddressKind::null ? 0 : sizeof(u32));
        if (!address || (packet.kind != AddressKind::null && packet.kind != AddressKind::memory) ||
            reinterpret_cast<std::uintptr_t>(*address) % alignof(u32) != 0)
            return nullptr;
        handles.push_back(*address);
    }
    return [drawing = *drawing, handles = std::move(handles)] {
        start_pictures_afresh();
        gpu.draw = drawing.draw;
        gpu.display = drawing.display;
        gpu.draw_mode_tpage = drawing.draw_mode_tpage;
        gpu.display_changed = drawing.display_changed != 0;
        gpu.drawn = buffer_at(gpu.draw.clip);
        if (DisplayPicture *shown = buffer_at(gpu.display.disp))
            gpu.shown = shown;
        gpu.ahead = nullptr;
        gpu.submitted = {};
        gpu.tim_cursor = nullptr;
        gpu.handles = handles;
        gpu.handle_of.clear();
        for (std::size_t i = 0; i < handles.size(); ++i)
            if (handles[i])
                gpu.handle_of.emplace(handles[i], static_cast<u32>(i));
    };
}

constexpr TextureArea video_memory = {0, 0, texture_store_width, texture_store_height};
constexpr std::size_t video_words = std::size_t{texture_store_width} * texture_store_height;

std::string capture_video(verdite::ByteWriter &out) {
    const std::vector<u16> words = renderer_textures().read(video_memory);
    out.bytes(std::as_bytes(std::span(words)));
    return "";
}

std::function<void()> read_video(verdite::ByteReader &in) {
    const auto bytes = in.bytes(video_words * sizeof(u16));
    if (!bytes)
        return nullptr;
    std::vector<u16> words(video_words);
    std::memcpy(words.data(), bytes->data(), bytes->size());
    return [words = std::move(words)] { renderer_textures().write(video_memory, words); };
}
} // namespace

const MachinePart graphics_part = {"graphics", capture_graphics, read_graphics};
const MachinePart video_part = {"video", capture_video, read_video};
} // namespace kf::psx

using namespace kf;
using namespace kf::psx;

void kf::drawing_set_options(const DrawingOptions &options) {
    scene_recorder().set_enabled(options.in_world);
    scene_recorder().judge_faces({options.subpixel, options.between_updates});
    glowing_effects().set_enabled(options.in_world && options.effect_lights);
    gpu.options = options;
    gpu.look_changed = true;
}

std::optional<float> kf::drawing_mirror_height() { return gpu.mirror.height(); }

extern "C" void kf_hook_texture_scrolled(int x, int y, int width, int height, int rows) {
    scrolling_textures().moved({x, y, width, height}, rows);
}

extern "C" void kf_hook_card_packets(const void *first, const void *end, enum KfCard card, enum KfCardPart part,
                                     const KfCardBox *inside) {
    const Card which = static_cast<Card>(card);
    std::optional<CropBox> box;
    if (inside)
        box = CropBox{static_cast<float>(inside->x), static_cast<float>(inside->y),
                      static_cast<float>(inside->x + inside->width), static_cast<float>(inside->y + inside->height)};
    gpu.cards.mark({first, end, part == KF_CARD_FRAME ? shortcuts_frame_look(which) : shortcuts_contents_look(which), box});
}

extern "C" int kf_hook_redrawing(void) { return gpu.redrawing ? 1 : 0; }

extern "C" void kf_hook_menu_showing(void) {
    if (std::exchange(gpu.look_changed, false))
        redraw_behind_menu();
}

extern "C" int kf_hook_blends_tiles(void) { return gpu.options.in_world && gpu.options.blend_tiles; }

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
    if (DisplayPicture *buffer = buffer_at(env->disp); buffer)
        gpu.shown = buffer;
    gpu.ahead = nullptr;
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
    const kf::ProfileScope scope(kf::ProfileSpot::draw_list);
    if (scene_recorder().camera())
        water().begin_picture(gpu.options.waves ? WaterMap::read : WaterMap::leave);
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
    scrolling_textures().picture_done();
    const bool of_world = scene_recorder().camera().has_value();
    gpu.cards.forget();
    Scene scene = scene_recorder().finish();
    scene.water = water().time();
    if (of_world) {
        gpu.world_geometry = geometry_now();
        gpu.look_changed = false;
        scene.point_lights = glowing_effects().finish_picture();
        scene.mirror_height = gpu.mirror.choose();
        scene_recorder().mirror_at(scene.mirror_height);
    }
    if (!gpu.drawn)
        return;
    gpu.drawn->set_scene(std::move(scene));
    gpu.drawn->set_textures(renderer_textures().snapshot());
    if (gpu.drawn->scene().camera && host_draws_between_updates() && !gpu.redrawing) {
        gpu.ahead = gpu.drawn;
        show(*gpu.ahead);
    }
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
            gpu.copies.push_back({words, std::nullopt, *kept, buffer.scene().camera.has_value()});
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
        gpu.copies.push_back({{}, to, *kept, false});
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
