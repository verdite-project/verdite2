#ifndef KF_RUNTIME_DISPLAY_PICTURE_H
#define KF_RUNTIME_DISPLAY_PICTURE_H
// One of the console's two display buffers as the list of what was put in it
// since it was last filled, instead of as pixels: the renderer draws that list
// at any resolution and from any camera. Knows no graphics API, so it tests on
// its own.

#include <kf/renderer/faces.h>
#include <kf/renderer/textures.h>
#include "scene_recorder.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace kf::psx {
inline constexpr int display_buffer_height = 240;

class DisplayPicture {
public:
    // origin: the buffer's first pixel in video memory.
    DisplayPicture(int origin_x, int origin_y) : origin_x_(origin_x), origin_y_(origin_y) {}

    // The buffer's part of a rectangle of video memory, in the buffer's pixels.
    [[nodiscard]] std::optional<TextureArea> part_of(const TextureArea &area) const;
    [[nodiscard]] TextureArea area() const { return {origin_x_, origin_y_, width_, display_buffer_height}; }
    // 320 or 640 pixels across, as the program draws and shows it.
    void set_width(int width) { width_ = width; }
    [[nodiscard]] int width() const { return width_; }

    // part: in the buffer's pixels. All of it starts the list afresh.
    void fill(const TextureArea &part, std::array<u8, 3> color);
    // Pixels written straight into the buffer, read from video memory, where they are too.
    void upload(const TextureArea &part);
    // A picture the renderer keeps, over all of it.
    void put_kept(u8 kept);
    // face: in the buffer's pixels, over what is there. words: video memory as it is drawn from.
    void draw(const DrawFace &face) { change().push_back({face, {}}); }
    void set_textures(TextureWords words) { textures_ = std::move(words); }
    // What the faces drawn since the last one refer to, when they are of the world.
    void set_scene(Scene scene);
    [[nodiscard]] const Scene &scene() const { return scene_; }
    // Null when what was uploaded since the last draw is still to be read from video memory.
    [[nodiscard]] const std::optional<TextureWords> &textures() const { return textures_; }

    [[nodiscard]] const FrameStyle &style() const { return style_; }
    // In drawing order, in the renderer's 320 columns.
    [[nodiscard]] std::vector<DrawFace> faces() const;
    // Another number after every change.
    [[nodiscard]] std::uint64_t version() const { return version_; }

private:
    struct Item {
        DrawFace face;
        std::optional<TextureArea> uploaded; // where the pixels it shows were written
    };
    std::vector<Item> &change();
    void start(FrameStyle style);
    void forget_what_uploads_hide();

    int origin_x_, origin_y_;
    int width_ = 320;
    FrameStyle style_;
    std::vector<Item> items_;
    Scene scene_;
    std::optional<TextureWords> textures_;
    std::uint64_t version_ = 0;
};
} // namespace kf::psx

#endif // KF_RUNTIME_DISPLAY_PICTURE_H
