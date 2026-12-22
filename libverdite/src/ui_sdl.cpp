// verdite/ui.h on SDL3 (verdite/ui_sdl.h)
#include <verdite/ui_sdl.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <span>
#include <utility>
#include <vector>

namespace verdite::ui {
namespace {

SDL_SystemCursor system_cursor(Cursor cursor) {
    switch (cursor) {
    case Cursor::Hand: return SDL_SYSTEM_CURSOR_POINTER;
    case Cursor::Text: return SDL_SYSTEM_CURSOR_TEXT;
    case Cursor::Arrow: break;
    }
    return SDL_SYSTEM_CURSOR_DEFAULT;
}

// The vertices a draw's indices reach (they count from its vertex_offset): how
// many, or nothing when they run past the frame's.
std::optional<std::size_t> vertices_reached(const Frame &frame, const Draw &draw) {
    if (draw.index_count == 0 || std::size_t{draw.first_index} + draw.index_count > frame.indices.size())
        return std::nullopt;
    std::uint32_t highest = 0;
    for (std::uint32_t i = 0; i < draw.index_count; ++i)
        highest = std::max(highest, frame.indices[draw.first_index + i]);
    const std::size_t count = std::size_t{highest} + 1;
    if (std::size_t{draw.vertex_offset} + count > frame.vertices.size())
        return std::nullopt;
    return count;
}

// A premultiplied texel as straight alpha. Where nothing shows, white: the launcher's textures are white masks and
// glyphs, which then keep their edges light when filtered.
void unpremultiply(std::span<std::uint8_t, 4> texel) {
    const unsigned alpha = texel[3];
    for (std::size_t i = 0; i < 3; ++i)
        texel[i] = alpha == 0 ? 255 : static_cast<std::uint8_t>(std::min(255u, (texel[i] * 255u + alpha / 2) / alpha));
}

float straight(std::uint8_t channel, std::uint8_t alpha) {
    return alpha == 0 ? 1.0f : std::min(1.0f, static_cast<float>(channel) / static_cast<float>(alpha));
}

} // namespace

SdlScreenHost::SdlScreenHost(std::string log_prefix) : log_prefix_(std::move(log_prefix)) {}

SdlScreenHost::~SdlScreenHost() {
    for (SDL_Cursor *cursor : cursors_) {
        if (cursor)
            SDL_DestroyCursor(cursor);
    }
}

double SdlScreenHost::seconds() const {
    return static_cast<double>(SDL_GetTicksNS()) / 1e9;
}

void SdlScreenHost::set_cursor(Cursor cursor) {
    const auto index = static_cast<std::size_t>(cursor);
    if (index >= cursors_.size())
        return;
    if (!cursors_[index])
        cursors_[index] = SDL_CreateSystemCursor(system_cursor(cursor));
    if (cursors_[index] && !SDL_SetCursor(cursors_[index]))
        std::fprintf(stderr, "%s the pointer's shape: %s\n", log_prefix_.c_str(), SDL_GetError());
}

void SdlScreenHost::set_clipboard(std::string_view utf8) {
    if (!SDL_SetClipboardText(std::string(utf8).c_str()))
        std::fprintf(stderr, "%s the clipboard: %s\n", log_prefix_.c_str(), SDL_GetError());
}

std::string SdlScreenHost::clipboard() const {
    char *text = SDL_GetClipboardText();
    std::string out = text ? text : "";
    SDL_free(text);
    return out;
}

void SdlScreenHost::log(std::string_view line) {
    std::fprintf(stderr, "%s %.*s\n", log_prefix_.c_str(), static_cast<int>(line.size()), line.data());
}

std::optional<TextKey> sdl_text_key(const SDL_KeyboardEvent &key) {
    const bool control = (key.mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI)) != 0;
    switch (key.key) {
    case SDLK_BACKSPACE: return TextKey::Backspace;
    case SDLK_DELETE: return TextKey::Delete;
    case SDLK_LEFT: return TextKey::Left;
    case SDLK_RIGHT: return TextKey::Right;
    case SDLK_UP: return TextKey::Up;
    case SDLK_DOWN: return TextKey::Down;
    case SDLK_HOME: return TextKey::Home;
    case SDLK_END: return TextKey::End;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return TextKey::Enter;
    case SDLK_TAB: return TextKey::Tab;
    case SDLK_ESCAPE: return TextKey::Escape;
    case SDLK_A: return control ? std::optional(TextKey::SelectAll) : std::nullopt;
    case SDLK_C: return control ? std::optional(TextKey::Copy) : std::nullopt;
    case SDLK_X: return control ? std::optional(TextKey::Cut) : std::nullopt;
    case SDLK_V: return control ? std::optional(TextKey::Paste) : std::nullopt;
    default: return std::nullopt;
    }
}

// SDL 3.4's software renderer draws a premultiplied quad wrongly when its two triangles meet on the 1-3 diagonal, as
// RmlUi's do (the texture's clear texels come out black): there the frame is drawn with straight alpha instead.
SdlFrameRenderer::SdlFrameRenderer(SDL_Renderer *renderer)
    : renderer_(renderer), straight_alpha_(std::string_view(SDL_GetRendererName(renderer) ? SDL_GetRendererName(renderer) : "") ==
                                           SDL_SOFTWARE_RENDERER) {}

SdlFrameRenderer::~SdlFrameRenderer() {
    for (auto &[id, texture] : textures_)
        SDL_DestroyTexture(texture);
}

void SdlFrameRenderer::upload(const TextureUpload &upload) {
    const std::size_t bytes = static_cast<std::size_t>(upload.width_px) * static_cast<std::size_t>(upload.height_px) * 4;
    if (upload.width_px <= 0 || upload.height_px <= 0 || upload.rgba.size() < bytes)
        return;
    std::vector<std::uint8_t> straight_rgba;
    if (straight_alpha_) {
        straight_rgba.assign(upload.rgba.begin(), upload.rgba.begin() + static_cast<std::ptrdiff_t>(bytes));
        for (std::size_t i = 0; i < bytes; i += 4)
            unpremultiply(std::span<std::uint8_t, 4>(straight_rgba.data() + i, 4));
    }
    const std::uint8_t *texels = straight_alpha_ ? straight_rgba.data() : upload.rgba.data();
    SDL_Texture *texture = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC,
                                             upload.width_px, upload.height_px);
    if (!texture || !SDL_UpdateTexture(texture, nullptr, texels, upload.width_px * 4) ||
        !SDL_SetTextureBlendMode(texture, blend_mode()) ||
        !SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR)) {
        std::fprintf(stderr, "[ui] a texture: %s\n", SDL_GetError());
        if (texture)
            SDL_DestroyTexture(texture);
        return;
    }
    if (auto old = textures_.find(upload.id); old != textures_.end())
        SDL_DestroyTexture(old->second);
    textures_[upload.id] = texture;
}

void SdlFrameRenderer::draw_one(const Frame &frame, const Draw &draw) {
    SDL_Texture *texture = nullptr;
    if (draw.texture != 0) {
        const auto found = textures_.find(draw.texture);
        if (found == textures_.end())
            return;
        texture = found->second;
    }
    const std::optional<std::size_t> count = vertices_reached(frame, draw);
    if (!count)
        return;
    std::vector<float> xy(*count * 2);
    std::vector<SDL_FColor> colours(*count);
    std::vector<float> uv(*count * 2);
    for (std::size_t i = 0; i < *count; ++i) {
        const Vertex &v = frame.vertices[draw.vertex_offset + i];
        xy[i * 2] = v.x + draw.translate_x;
        xy[i * 2 + 1] = v.y + draw.translate_y;
        colours[i] = straight_alpha_ ? SDL_FColor{straight(v.r, v.a), straight(v.g, v.a), straight(v.b, v.a),
                                                  static_cast<float>(v.a) / 255.0f}
                                     : SDL_FColor{static_cast<float>(v.r) / 255.0f, static_cast<float>(v.g) / 255.0f,
                                                  static_cast<float>(v.b) / 255.0f, static_cast<float>(v.a) / 255.0f};
        uv[i * 2] = v.u;
        uv[i * 2 + 1] = v.v;
    }
    const SDL_Rect clip{draw.clip.x, draw.clip.y, draw.clip.width, draw.clip.height};
    SDL_SetRenderClipRect(renderer_, draw.clipped ? &clip : nullptr);
    if (!SDL_RenderGeometryRaw(renderer_, texture, xy.data(), sizeof(float) * 2, colours.data(),
                               sizeof(SDL_FColor), uv.data(), sizeof(float) * 2, static_cast<int>(*count),
                               &frame.indices[draw.first_index], static_cast<int>(draw.index_count),
                               sizeof(std::uint32_t)))
        std::fprintf(stderr, "[ui] drawing: %s\n", SDL_GetError());
}

void SdlFrameRenderer::draw(const Frame &frame) {
    for (const TextureUpload &each : frame.uploads)
        upload(each);
    SDL_SetRenderDrawBlendMode(renderer_, blend_mode());
    for (const Draw &each : frame.draws)
        draw_one(frame, each);
    SDL_SetRenderClipRect(renderer_, nullptr);
    for (TextureId id : frame.releases) {
        const auto found = textures_.find(id);
        if (found == textures_.end())
            continue;
        SDL_DestroyTexture(found->second);
        textures_.erase(found);
    }
}

} // namespace verdite::ui
