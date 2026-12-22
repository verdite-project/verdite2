#include <kf/renderer/renderer.h>

#include <GLES3/gl3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <vector>

// Adapted from the King's Field port renderer. The color target here is the
// whole frame buffer, so drawing areas, image transfers and the display area
// share one coordinate space. GL rows equal frame-buffer rows; presentation flips.

namespace kf {
namespace {
constexpr int display_aspect_width = 4;
constexpr int display_aspect_height = 3;
constexpr GLint shader_texture_solid = 0;
constexpr GLint shader_texture_modulated = 1;
constexpr GLint shader_texture_raw = 2;
constexpr float maximum_triangle_width = 1023;
constexpr float maximum_triangle_height = 511;

GLuint shader(GLenum type, const char *source, char *error, std::size_t size) {
    const auto object = glCreateShader(type);
    glShaderSource(object, 1, &source, nullptr);
    glCompileShader(object);
    GLint good = 0;
    glGetShaderiv(object, GL_COMPILE_STATUS, &good);
    if (!good) {
        glGetShaderInfoLog(object, static_cast<GLsizei>(size), nullptr, error);
        glDeleteShader(object);
        return 0;
    }
    return object;
}

GLuint make_target_texture(int width, int height) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return texture;
}

u8 expand5(unsigned value) {
    return static_cast<u8>((value << 3) | (value >> 2));
}

GLuint make_framebuffer(GLuint texture) {
    GLuint framebuffer = 0;
    glGenFramebuffers(1, &framebuffer);
    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    const bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (complete)
        return framebuffer;
    glDeleteFramebuffers(1, &framebuffer);
    return 0;
}

// Frame-buffer pixels to target pixels.
int target_x(const Renderer *renderer, int x) { return (x + renderer->margin) * renderer->scale; }
int target_y(const Renderer *renderer, int y) { return y * renderer->scale; }
int target_width(const Renderer *renderer) { return (vram_width + 2 * renderer->margin) * renderer->scale; }
int target_height(const Renderer *renderer) { return vram_height * renderer->scale; }

// A draw or clear of the whole display buffer reaches into the margins.
struct Columns {
    int left, right;
};
bool same_area(const DisplayArea &a, int x, int y, int width, int height) {
    return a.x == x && a.y == y && a.width == width && a.height == height;
}

bool has_margins(const Renderer *renderer, const DisplayArea &buffer) {
    return std::any_of(renderer->widened_buffers.begin(), renderer->widened_buffers.end(),
                       [&](const DisplayArea &a) { return same_area(a, buffer.x, buffer.y, buffer.width, buffer.height); });
}

// A draw or clear of a whole display-sized buffer: it takes the margins too,
// and the buffer is presented with them from now on.
Columns widened(Renderer *renderer, int x, int y, int width, int height) {
    const auto &display = renderer->display;
    if (renderer->margin == 0 || x != display.x || width != display.width || height != display.height)
        return {x, x + width};
    if (!has_margins(renderer, {x, y, width, height}))
        renderer->widened_buffers.push_back({x, y, width, height});
    return {x - renderer->margin, x + width + renderer->margin};
}

// An image upload covering a buffer makes it a picture again.
void forget_margins(Renderer *renderer, int x, int y, int width, int height) {
    std::erase_if(renderer->widened_buffers, [&](const DisplayArea &a) {
        return x <= a.x && y <= a.y && x + width >= a.x + a.width && y + height >= a.y + a.height;
    });
}

void blit_staging_piece(const Renderer *renderer, int x, int y, int width, int height) {
    if (width <= 0 || height <= 0)
        return;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, renderer->staging_framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, renderer->framebuffer);
    glBlitFramebuffer(x, y, x + width, y + height, target_x(renderer, x), target_y(renderer, y),
                      target_x(renderer, x + width), target_y(renderer, y + height), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

// A frame-buffer rectangle, 1x, from the staging target into the scaled target.
// The display buffers' right margin shares target columns with the frame-buffer
// columns after them; those keep the picture, and reads take the texel mirror
// there (renderer_read_vram).
void blit_staging_to_target(const Renderer *renderer, int x, int y, int width, int height) {
    const int margin_left = renderer->display.x + renderer->display.width;
    const int margin_right = margin_left + renderer->margin;
    if (renderer->margin == 0 || x + width <= margin_left || x >= margin_right) {
        blit_staging_piece(renderer, x, y, width, height);
        return;
    }
    blit_staging_piece(renderer, x, y, margin_left - x, height);
    blit_staging_piece(renderer, margin_right, y, x + width - margin_right, height);
}

// The scaled frame buffer and its backdrop copy, at the renderer's scale and margin.
bool make_targets(Renderer *renderer) {
    renderer->color_texture = make_target_texture(target_width(renderer), target_height(renderer));
    renderer->framebuffer = make_framebuffer(renderer->color_texture);
    renderer->blend_texture = make_target_texture(target_width(renderer), target_height(renderer));
    renderer->blend_framebuffer = make_framebuffer(renderer->blend_texture);
    return renderer->framebuffer && renderer->blend_framebuffer;
}

void delete_targets(Renderer *renderer) {
    glDeleteTextures(1, &renderer->color_texture);
    glDeleteTextures(1, &renderer->blend_texture);
    glDeleteFramebuffers(1, &renderer->framebuffer);
    glDeleteFramebuffers(1, &renderer->blend_framebuffer);
}

void set_target_uniforms(const Renderer *renderer) {
    glUseProgram(renderer->program);
    glUniform1i(glGetUniformLocation(renderer->program, "scale"), renderer->scale);
    glUniform1i(glGetUniformLocation(renderer->program, "margin"), renderer->margin);
    glUniform2f(glGetUniformLocation(renderer->program, "target_columns"),
                static_cast<float>(vram_width + 2 * renderer->margin), static_cast<float>(renderer->margin));
}
}

bool renderer_init(Renderer *renderer, int scale, int margin, char *error, std::size_t size) {
    renderer->scale = std::clamp(scale, 1, renderer_max_scale);
    renderer->margin = std::clamp(margin, 0, renderer_max_margin);
    const auto vertex = shader(GL_VERTEX_SHADER, R"(#version 300 es
layout(location=0) in vec2 position;
layout(location=1) in vec2 texcoord;
layout(location=2) in vec4 color;
uniform int texture_mode;
uniform vec2 target_columns; // the target's width in frame-buffer pixels, and its left margin
out vec2 uv; out vec4 tint;
const int texture_solid=0;
const float rgb8_max=255.0;
const float modulation_unity=128.0;
void main() {
    gl_Position=vec4((position.x+target_columns.y)/(target_columns.x*0.5)-1.0,position.y/256.0-1.0,0.0,1.0);
    uv=texcoord;
    tint=vec4(floor(color.rgb*(texture_mode==texture_solid ? rgb8_max : modulation_unity)+0.5),color.a);
}
)", error, size);
    if (!vertex)
        return false;
    const auto fragment = shader(GL_FRAGMENT_SHADER, R"(#version 300 es
precision highp float;
precision highp int;
uniform sampler2D image;
uniform sampler2D backdrop;
uniform int texture_mode;
uniform int dither_enabled;
uniform int blend_mode;
uniform int scale;
uniform int margin;
uniform int true_color;
in vec2 uv; in vec4 tint;
out vec4 pixel;
const int texture_solid=0, texture_modulated=1, texture_raw=2;
const int blend_opaque=0, blend_average=1, blend_add=2, blend_subtract=3, blend_add_quarter=4;
const float rgb8_max=255.0;
const int rgb5_max=31, rgb_expansion_shift=3, rgb_replication_shift=2;
const int modulation_shift=4;
const int dither_period=4, dither_mask=dither_period-1;
const float stp_alpha_threshold=0.75;
const int dither_offsets[dither_period*dither_period]=int[dither_period*dither_period](
    -4,0,-3,1, 2,-2,3,-1, -3,1,-4,0, 3,-1,2,-2);
void main() {
    vec4 sample_color=texture(image,uv);
    if(sample_color.a==0.0) discard;
    bool stp=texture_mode!=texture_solid && sample_color.a<stp_alpha_threshold;
    ivec3 shade=ivec3(clamp(floor(tint.rgb),0.0,rgb8_max));
    ivec3 texel=ivec3(floor(sample_color.rgb*float(rgb5_max)+0.5));
    ivec3 foreground=shade;
    if(texture_mode==texture_modulated) foreground=(texel*shade)>>modulation_shift;
    if(texture_mode==texture_raw) foreground=texel<<rgb_expansion_shift;
    ivec2 destination=ivec2(gl_FragCoord.xy);
    if(true_color!=0) {
        // 8 bits a channel throughout: the texel as its 8-bit expansion,
        // modulation by 128ths, blending without rounding to 5 bits.
        vec3 texel8=floor(sample_color.rgb*rgb8_max+0.5);
        vec3 front=vec3(shade);
        if(texture_mode==texture_modulated) front=floor(texel8*vec3(shade)/128.0);
        if(texture_mode==texture_raw) front=texel8;
        front=clamp(front,0.0,rgb8_max);
        if(blend_mode!=blend_opaque && (texture_mode==texture_solid || stp)) {
            vec3 back=floor(texelFetch(backdrop,destination,0).rgb*rgb8_max+0.5);
            if(blend_mode==blend_average) front=floor((back+front)*0.5);
            if(blend_mode==blend_add) front=back+front;
            if(blend_mode==blend_subtract) front=back-front;
            if(blend_mode==blend_add_quarter) front=back+floor(front*0.25);
            front=clamp(front,0.0,rgb8_max);
        }
        pixel=vec4(front/rgb8_max,stp ? 1.0 : 0.0);
        return;
    }
    ivec2 console_pixel=destination/scale-ivec2(margin,0); // the dither pattern stays on the console's pixels
    int offset=0;
    if(dither_enabled!=0)
        offset=dither_offsets[(console_pixel.y&dither_mask)*dither_period+(console_pixel.x&dither_mask)];
    foreground=clamp((foreground+ivec3(offset))>>rgb_expansion_shift,ivec3(0),ivec3(rgb5_max));
    if(blend_mode!=blend_opaque && (texture_mode==texture_solid || stp)) {
        ivec3 background=ivec3(floor(texelFetch(backdrop,destination,0).rgb*float(rgb5_max)+0.5));
        if(blend_mode==blend_average) foreground=(background+foreground)>>1;
        if(blend_mode==blend_add) foreground=background+foreground;
        if(blend_mode==blend_subtract) foreground=background-foreground;
        if(blend_mode==blend_add_quarter) foreground=background+(foreground>>2);
        foreground=clamp(foreground,ivec3(0),ivec3(rgb5_max));
    }
    ivec3 expanded=(foreground<<rgb_expansion_shift)|(foreground>>rgb_replication_shift);
    pixel=vec4(vec3(expanded)/rgb8_max,stp ? 1.0 : 0.0);
}
)", error, size);
    if (!fragment) {
        glDeleteShader(vertex);
        return false;
    }
    renderer->program = glCreateProgram();
    glAttachShader(renderer->program, vertex);
    glAttachShader(renderer->program, fragment);
    glLinkProgram(renderer->program);
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    GLint good = 0;
    glGetProgramiv(renderer->program, GL_LINK_STATUS, &good);
    if (!good) {
        glGetProgramInfoLog(renderer->program, static_cast<GLsizei>(size), nullptr, error);
        renderer_release(renderer);
        return false;
    }
    glGenVertexArrays(1, &renderer->vao);
    glBindVertexArray(renderer->vao);
    glGenBuffers(1, &renderer->buffer);
    glBindBuffer(GL_ARRAY_BUFFER, renderer->buffer);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void *>(offsetof(Vertex, u)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void *>(offsetof(Vertex, r)));
    const bool targets = make_targets(renderer);
    renderer->staging_texture = make_target_texture(vram_width, vram_height);
    renderer->staging_framebuffer = make_framebuffer(renderer->staging_texture);
    if (!targets || !renderer->staging_framebuffer) {
        std::snprintf(error, size, "Cannot create the frame-buffer render targets at scale %d.", renderer->scale);
        renderer_release(renderer);
        return false;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, renderer->framebuffer);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    const Image solid{1, 1, {255, 255, 255, 255}};
    renderer->white_texture = renderer_upload(&solid);
    if (!renderer->white_texture) {
        std::snprintf(error, size, "Cannot create solid-color material.");
        renderer_release(renderer);
        return false;
    }
    glUseProgram(renderer->program);
    glUniform1i(glGetUniformLocation(renderer->program, "image"), 0);
    glUniform1i(glGetUniformLocation(renderer->program, "backdrop"), 1);
    glUniform1i(glGetUniformLocation(renderer->program, "true_color"), 0);
    set_target_uniforms(renderer);
    renderer->display = {0, 0, 320, 240};
    return glGetError() == GL_NO_ERROR;
}

void renderer_set_true_color(Renderer *renderer, bool true_color) {
    renderer->true_color = true_color;
    glUseProgram(renderer->program);
    glUniform1i(glGetUniformLocation(renderer->program, "true_color"), true_color ? 1 : 0);
}

bool renderer_set_target(Renderer *renderer, int scale, int margin) {
    scale = std::clamp(scale, 1, renderer_max_scale);
    margin = std::clamp(margin, 0, renderer_max_margin);
    if (scale == renderer->scale && margin == renderer->margin)
        return true;
    Renderer old = *renderer;
    renderer->scale = scale;
    renderer->margin = margin;
    if (!make_targets(renderer)) {
        delete_targets(renderer);
        *renderer = old;
        return false;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, renderer->framebuffer);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, old.framebuffer);
    glBlitFramebuffer(target_x(&old, 0), 0, target_x(&old, vram_width), target_height(&old), target_x(renderer, 0), 0,
                      target_x(renderer, vram_width), target_height(renderer), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // The margins were not copied: a buffer has them again once it is drawn.
    renderer->widened_buffers.clear();
    delete_targets(&old);
    set_target_uniforms(renderer);
    return glGetError() == GL_NO_ERROR;
}

void renderer_release(Renderer *renderer) {
    texture_store_release(&renderer->textures);
    renderer_delete_texture(renderer->white_texture);
    glDeleteProgram(renderer->program);
    glDeleteBuffers(1, &renderer->buffer);
    glDeleteVertexArrays(1, &renderer->vao);
    delete_targets(renderer);
    glDeleteTextures(1, &renderer->staging_texture);
    glDeleteFramebuffers(1, &renderer->staging_framebuffer);
    *renderer = {};
}

TextureId renderer_upload(const Image *image) {
    GLuint texture = 0;
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, static_cast<GLsizei>(image->width), static_cast<GLsizei>(image->height),
                 0, GL_RGBA, GL_UNSIGNED_BYTE, image->rgba.data());
    if (glGetError() != GL_NO_ERROR) {
        glDeleteTextures(1, &texture);
        return 0;
    }
    return texture;
}

void renderer_delete_texture(TextureId texture) {
    glDeleteTextures(1, &texture);
}

bool renderer_draw_faces(Renderer *renderer, const DrawFace *faces, std::size_t count, const DrawArea &area) {
    const Columns columns = widened(renderer, area.x, area.y, area.width, area.height);
    const int left = std::clamp(columns.left, -renderer->margin, vram_width + renderer->margin);
    const int top = std::clamp(area.y, 0, vram_height);
    const int right = std::clamp(columns.right, left, vram_width + renderer->margin);
    const int bottom = std::clamp(area.y + area.height, top, vram_height);
    if (right <= left || bottom <= top || count == 0)
        return true;
    const int scale = renderer->scale;
    glBindFramebuffer(GL_FRAMEBUFFER, renderer->framebuffer);
    glViewport(0, 0, target_width(renderer), target_height(renderer));
    glEnable(GL_SCISSOR_TEST);
    glScissor(target_x(renderer, left), target_y(renderer, top), (right - left) * scale, (bottom - top) * scale);
    glDisable(GL_DITHER);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glUseProgram(renderer->program);
    glBindVertexArray(renderer->vao);
    glBindBuffer(GL_ARRAY_BUFFER, renderer->buffer);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, renderer->blend_texture);
    // A texture decoded below (texture_store_resolve) binds on the active unit;
    // on unit 1 it would take the backdrop's place.
    glActiveTexture(GL_TEXTURE0);
    const auto texture_mode = glGetUniformLocation(renderer->program, "texture_mode");
    const auto dither_enabled = glGetUniformLocation(renderer->program, "dither_enabled");
    const auto blend_mode = glGetUniformLocation(renderer->program, "blend_mode");
    bool good = true;
    for (std::size_t f = 0; f < count; ++f) {
        const auto &face = faces[f];
        const bool textured = face.material.kind == SurfaceKind::Texture;
        const auto texture = textured ? texture_store_resolve(&renderer->textures, face.material.source)
                                      : renderer->white_texture;
        if (!texture) {
            good = false;
            continue;
        }
        const bool dither = area.dither && (textured ? face.material.color_mode == TextureColorMode::Modulated
                                                     : face.shading == FaceShading::Gouraud);
        constexpr std::array<std::array<int, 3>, 2> halves = {{{0, 1, 2}, {1, 3, 2}}};
        const int triangle_count = face.shape == FaceShape::Quad ? 2 : 1;
        for (int t = 0; t < triangle_count; ++t) {
            const std::array<Vertex, 3> vertices = {face.vertices[halves[t][0]], face.vertices[halves[t][1]],
                                                    face.vertices[halves[t][2]]};
            const float min_x = std::min({vertices[0].x, vertices[1].x, vertices[2].x});
            const float max_x = std::max({vertices[0].x, vertices[1].x, vertices[2].x});
            const float min_y = std::min({vertices[0].y, vertices[1].y, vertices[2].y});
            const float max_y = std::max({vertices[0].y, vertices[1].y, vertices[2].y});
            // The original rasterizer rejects oversized triangles before clipping.
            if (max_x - min_x > maximum_triangle_width || max_y - min_y > maximum_triangle_height)
                continue;
            if (face.material.blend != BlendMode::opaque) {
                const auto x0 = std::clamp(static_cast<int>(std::floor(min_x)), left, right);
                const auto x1 = std::clamp(static_cast<int>(std::ceil(max_x)), left, right);
                const auto y0 = std::clamp(static_cast<int>(std::floor(min_y)), top, bottom);
                const auto y1 = std::clamp(static_cast<int>(std::ceil(max_y)), top, bottom);
                if (x1 <= x0 || y1 <= y0)
                    continue;
                // Reading the attached target in a shader is undefined; snapshot the bounds.
                glActiveTexture(GL_TEXTURE1);
                glCopyTexSubImage2D(GL_TEXTURE_2D, 0, target_x(renderer, x0), target_y(renderer, y0),
                                    target_x(renderer, x0), target_y(renderer, y0), (x1 - x0) * scale,
                                    (y1 - y0) * scale);
            }
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D, texture);
            glBufferData(GL_ARRAY_BUFFER, sizeof vertices, vertices.data(), GL_STREAM_DRAW);
            glUniform1i(texture_mode, !textured ? shader_texture_solid
                                     : face.material.color_mode == TextureColorMode::Modulated ? shader_texture_modulated
                                                                                              : shader_texture_raw);
            glUniform1i(dither_enabled, dither ? 1 : 0);
            glUniform1i(blend_mode, static_cast<GLint>(face.material.blend));
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
    }
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return good;
}

void renderer_fill(Renderer *renderer, int x, int y, int width, int height, u8 red, u8 green, u8 blue) {
    x = std::clamp(x, 0, vram_width);
    y = std::clamp(y, 0, vram_height);
    width = std::clamp(width, 0, vram_width - x);
    height = std::clamp(height, 0, vram_height - y);
    if (!width || !height)
        return;
    const Columns columns = widened(renderer, x, y, width, height);
    glBindFramebuffer(GL_FRAMEBUFFER, renderer->framebuffer);
    glEnable(GL_SCISSOR_TEST);
    glScissor(target_x(renderer, columns.left), target_y(renderer, y), target_x(renderer, columns.right) -
              target_x(renderer, columns.left), height * renderer->scale);
    if (renderer->true_color)
        glClearColor(red / 255.0f, green / 255.0f, blue / 255.0f, 0);
    else
        glClearColor(expand5(red >> 3) / 255.0f, expand5(green >> 3) / 255.0f, expand5(blue >> 3) / 255.0f, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    const u16 word = static_cast<u16>((red >> 3) | ((green >> 3) << 5) | ((blue >> 3) << 10));
    std::vector<u16> words(std::size_t(width) * height, word);
    texture_store_write(&renderer->textures, x, y, width, height, words.data());
}

void renderer_write_vram(Renderer *renderer, int x, int y, int width, int height, const u16 *words) {
    if (width <= 0 || height <= 0)
        return;
    texture_store_write(&renderer->textures, x, y, width, height, words);
    forget_margins(renderer, x, y, width, height);
    std::vector<u8> rgba(std::size_t(width) * height * 4);
    for (std::size_t i = 0; i < std::size_t(width) * height; ++i) {
        const auto word = words[i];
        rgba[i * 4 + 0] = expand5(word & 31);
        rgba[i * 4 + 1] = expand5((word >> 5) & 31);
        rgba[i * 4 + 2] = expand5((word >> 10) & 31);
        rgba[i * 4 + 3] = (word & 0x8000) ? 255 : 0;
    }
    // Uploaded at the console's resolution, then scaled into the target.
    glBindTexture(GL_TEXTURE_2D, renderer->staging_texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    // Most transfers lie inside the frame buffer: one upload. Each upload can
    // stall a GL driver, and the movies write 20 slices a frame.
    if (x >= 0 && y >= 0 && x + width <= vram_width && y + height <= vram_height) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
        blit_staging_to_target(renderer, x, y, width, height);
        return;
    }
    // Transfers wrap at the frame-buffer edges; split into in-bounds pieces.
    for (int row = 0; row < height; ++row) {
        const int ty = (y + row) & (vram_height - 1);
        int column = 0;
        while (column < width) {
            const int tx = (x + column) & (vram_width - 1);
            const int run = std::min(width - column, vram_width - tx);
            glTexSubImage2D(GL_TEXTURE_2D, 0, tx, ty, run, 1, GL_RGBA, GL_UNSIGNED_BYTE,
                            rgba.data() + (std::size_t(row) * width + column) * 4);
            blit_staging_to_target(renderer, tx, ty, run, 1);
            column += run;
        }
    }
}

void renderer_read_vram(Renderer *renderer, int x, int y, int width, int height, u16 *words) {
    if (width <= 0 || height <= 0)
        return;
    std::vector<u8> rgba(std::size_t(width) * height * 4);
    // Down to the console's resolution through the staging target, one sample a pixel.
    glBindFramebuffer(GL_READ_FRAMEBUFFER, renderer->framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, renderer->staging_framebuffer);
    glBlitFramebuffer(target_x(renderer, 0), 0, target_x(renderer, vram_width), target_height(renderer), 0, 0,
                      vram_width, vram_height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, renderer->staging_framebuffer);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    for (int row = 0; row < height; ++row) {
        const int ty = (y + row) & (vram_height - 1);
        int column = 0;
        while (column < width) {
            const int tx = (x + column) & (vram_width - 1);
            const int run = std::min(width - column, vram_width - tx);
            glReadPixels(tx, ty, run, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data() + (std::size_t(row) * width + column) * 4);
            column += run;
        }
    }
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    for (std::size_t i = 0; i < std::size_t(width) * height; ++i)
        words[i] = static_cast<u16>((rgba[i * 4] >> 3) | ((rgba[i * 4 + 1] >> 3) << 5) | ((rgba[i * 4 + 2] >> 3) << 10) |
                                    (rgba[i * 4 + 3] >= 128 ? 0x8000 : 0));
    // The display buffers' right margin shares the target with the frame-buffer
    // columns after them (texture pages): those columns are the texel mirror's.
    const auto &mirror = renderer->textures.words;
    const int margin_left = renderer->display.x + renderer->display.width;
    if (renderer->margin == 0 || mirror.size() < std::size_t(vram_width) * vram_height)
        return;
    for (int row = 0; row < height; ++row)
        for (int column = 0; column < width; ++column) {
            const int tx = (x + column) & (vram_width - 1), ty = (y + row) & (vram_height - 1);
            if (tx >= margin_left && tx < margin_left + renderer->margin)
                words[std::size_t(row) * width + column] = mirror[std::size_t(ty) * vram_width + tx];
        }
}

void renderer_move_vram(Renderer *renderer, int x, int y, int width, int height, int to_x, int to_y) {
    if (width <= 0 || height <= 0)
        return;
    std::vector<u16> words(std::size_t(width) * height);
    renderer_read_vram(renderer, x, y, width, height, words.data());
    const auto inside = [](int left, int top, int w, int h) {
        return left >= 0 && top >= 0 && left + w <= vram_width && top + h <= vram_height;
    };
    if (!inside(x, y, width, height) || !inside(to_x, to_y, width, height)) {
        renderer_write_vram(renderer, to_x, to_y, width, height, words.data()); // wraps: at 1x
        return;
    }
    // The texel mirror takes the words; the target copies at its own resolution,
    // through the blend copy so overlapping rectangles read the old pixels.
    texture_store_write(&renderer->textures, to_x, to_y, width, height, words.data());
    const int x0 = target_x(renderer, x), y0 = target_y(renderer, y);
    const int x1 = target_x(renderer, x + width), y1 = target_y(renderer, y + height);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, renderer->framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, renderer->blend_framebuffer);
    glBlitFramebuffer(x0, y0, x1, y1, x0, y0, x1, y1, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, renderer->blend_framebuffer);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, renderer->framebuffer);
    glBlitFramebuffer(x0, y0, x1, y1, target_x(renderer, to_x), target_y(renderer, to_y),
                      target_x(renderer, to_x + width), target_y(renderer, to_y + height), GL_COLOR_BUFFER_BIT,
                      GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void renderer_set_display(Renderer *renderer, DisplayArea display) {
    renderer->display = display;
}

Image renderer_read_display(const Renderer *renderer) {
    const auto &display = renderer->display;
    const int scale = renderer->scale;
    const int left = std::clamp(display.x, 0, vram_width), top = std::clamp(display.y, 0, vram_height);
    const int width = std::clamp(display.width, 0, vram_width - left) + 2 * renderer->margin;
    const int height = std::clamp(display.height, 0, vram_height - top);
    Image image{static_cast<u32>(width * scale), static_cast<u32>(height * scale), {}};
    image.rgba.resize(std::size_t(image.width) * image.height * 4);
    if (image.rgba.empty())
        return image;
    glBindFramebuffer(GL_READ_FRAMEBUFFER, renderer->framebuffer);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(target_x(renderer, left - renderer->margin), target_y(renderer, top),
                 static_cast<GLsizei>(image.width), static_cast<GLsizei>(image.height),
                 GL_RGBA, GL_UNSIGNED_BYTE, image.rgba.data());
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    if (renderer->margin != 0 && !has_margins(renderer, display)) {
        const std::size_t margin_bytes = std::size_t(renderer->margin) * scale * 4;
        for (u32 row = 0; row < image.height; ++row) {
            u8 *line = image.rgba.data() + std::size_t(row) * image.width * 4;
            std::fill(line, line + margin_bytes, u8{0});
            std::fill(line + image.width * 4 - margin_bytes, line + image.width * 4, u8{0});
        }
    }
    return image;
}

void renderer_present(const Renderer *renderer, int width, int height) {
    if (width <= 0 || height <= 0)
        return;
    const auto &display = renderer->display;
    glDisable(GL_SCISSOR_TEST);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
    glClearColor(0, 0, 0, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    // The console's 4:3 over its display width, widened with the margins.
    const int picture_columns = std::max(display.width, 1) + 2 * renderer->margin;
    const long aspect_width = long(display_aspect_width) * picture_columns;
    const long aspect_height = long(display_aspect_height) * std::max(display.width, 1);
    int target_width = width, target_height = static_cast<int>(width * aspect_height / aspect_width);
    if (target_height > height) {
        target_height = height;
        target_width = static_cast<int>(height * aspect_width / aspect_height);
    }
    const int x = (width - target_width) / 2, y = (height - target_height) / 2;
    const int source_x = std::clamp(display.x, 0, vram_width);
    const int source_y = std::clamp(display.y, 0, vram_height);
    const int source_right = std::clamp(display.x + display.width, source_x, vram_width);
    const int source_bottom = std::clamp(display.y + display.height, source_y, vram_height);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, renderer->framebuffer);
    // Frame-buffer row zero is the top of the display; window rows grow upward.
    if (has_margins(renderer, display) || renderer->margin == 0) {
        glBlitFramebuffer(target_x(renderer, source_x - renderer->margin), target_y(renderer, source_y),
                          target_x(renderer, source_right + renderer->margin), target_y(renderer, source_bottom), x,
                          y + target_height, x + target_width, y, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    } else {
        // A picture: the original columns in the middle, the margins left black.
        const int inset = static_cast<int>(long(target_width) * renderer->margin / picture_columns);
        glBlitFramebuffer(target_x(renderer, source_x), target_y(renderer, source_y), target_x(renderer, source_right),
                          target_y(renderer, source_bottom), x + inset, y + target_height, x + target_width - inset, y,
                          GL_COLOR_BUFFER_BIT, GL_NEAREST);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}
} // namespace kf
