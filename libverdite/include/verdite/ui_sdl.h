#ifndef VERDITE_UI_SDL_H
#define VERDITE_UI_SDL_H
// verdite/ui.h on SDL3: the host RmlUi needs (clock, pointer shapes,
// clipboard, log), SDL's keys for text fields, and drawing a recorded frame
// with SDL's own 2D renderer, for a window with no game behind it (a
// launcher: it opens where the game's GPU needs cannot be met). From
// holyland's launcher/window.cpp. Main thread.
#include <SDL3/SDL.h>

#include <verdite/ui.h>
#include <verdite/ui_frame.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace verdite::ui {

class SdlScreenHost final : public ScreenHost {
public:
    // `log_prefix` begins each of RmlUi's lines on stderr ("[ui]").
    explicit SdlScreenHost(std::string log_prefix);
    ~SdlScreenHost() override;
    SdlScreenHost(const SdlScreenHost &) = delete;
    SdlScreenHost &operator=(const SdlScreenHost &) = delete;

    [[nodiscard]] double seconds() const override;
    void set_cursor(Cursor cursor) override;
    void set_clipboard(std::string_view utf8) override;
    [[nodiscard]] std::string clipboard() const override;
    void log(std::string_view line) override;

private:
    std::string log_prefix_;
    std::array<SDL_Cursor *, 3> cursors_{};
};

// The key a text field takes for SDL's key (Ctrl or Cmd with A, C, X, V for
// the selection's), or nothing.
[[nodiscard]] std::optional<TextKey> sdl_text_key(const SDL_KeyboardEvent &key);

// Draws frames on one SDL_Renderer: each frame's uploads made into textures,
// its triangles drawn in order (premultiplied, clipped), its releases let go.
// The caller clears before and presents after. Every texture is gone with it.
class SdlFrameRenderer {
public:
    explicit SdlFrameRenderer(SDL_Renderer *renderer);   // borrowed; outlives this
    ~SdlFrameRenderer();
    SdlFrameRenderer(const SdlFrameRenderer &) = delete;
    SdlFrameRenderer &operator=(const SdlFrameRenderer &) = delete;

    void draw(const Frame &frame);

private:
    void upload(const TextureUpload &upload);
    void draw_one(const Frame &frame, const Draw &draw);
    [[nodiscard]] SDL_BlendMode blend_mode() const {
        return straight_alpha_ ? SDL_BLENDMODE_BLEND : SDL_BLENDMODE_BLEND_PREMULTIPLIED;
    }

    SDL_Renderer *renderer_;
    bool straight_alpha_; // (SDL's software renderer: ui_sdl.cpp)
    std::unordered_map<TextureId, SDL_Texture *> textures_;
};

} // namespace verdite::ui

#endif // VERDITE_UI_SDL_H
