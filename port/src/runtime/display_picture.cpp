#include "display_picture.h"

#include <kf/renderer/constants.h>

#include <algorithm>

namespace kf::psx {
namespace {
bool covers(const TextureArea &outer, const TextureArea &inner) {
    return outer.x <= inner.x && outer.y <= inner.y && outer.x + outer.width >= inner.x + inner.width &&
           outer.y + outer.height >= inner.y + inner.height;
}

DrawFace quad(const TextureArea &area) {
    DrawFace face{};
    face.shape = FaceShape::Quad;
    face.dithered = false;
    for (int i = 0; i < 4; ++i) {
        Vertex &corner = face.vertices[static_cast<std::size_t>(i)];
        corner.x = static_cast<float>(area.x + ((i & 1) != 0 ? area.width : 0));
        corner.y = static_cast<float>(area.y + ((i & 2) != 0 ? area.height : 0));
        corner.r = corner.g = corner.b = corner.a = 1;
    }
    return face;
}

DrawFace solid(const TextureArea &area, std::array<u8, 3> color) {
    DrawFace face = quad(area);
    for (Vertex &corner : face.vertices) {
        corner.r = static_cast<float>(color[0]) / color8_scale;
        corner.g = static_cast<float>(color[1]) / color8_scale;
        corner.b = static_cast<float>(color[2]) / color8_scale;
    }
    return face;
}
} // namespace

std::optional<TextureArea> DisplayPicture::part_of(const TextureArea &area) const {
    const int left = std::max(area.x - origin_x_, 0), top = std::max(area.y - origin_y_, 0);
    const int right = std::min(area.x + area.width - origin_x_, width_);
    const int bottom = std::min(area.y + area.height - origin_y_, display_buffer_height);
    if (right <= left || bottom <= top)
        return std::nullopt;
    return TextureArea{left, top, right - left, bottom - top};
}

std::vector<DisplayPicture::Item> &DisplayPicture::change() {
    ++version_;
    return items_;
}

void DisplayPicture::start(FrameStyle style) {
    change().clear();
    scene_ = {};
    style_ = style;
}

void DisplayPicture::fill(const TextureArea &part, std::array<u8, 3> color) {
    if (covers(part, {0, 0, width_, display_buffer_height}))
        start({color, std::nullopt});
    else
        change().push_back({solid(part, color), {}});
}

void DisplayPicture::upload(const TextureArea &part) {
    if (covers(part, {0, 0, width_, display_buffer_height}))
        start({});
    std::vector<Item> &items = change();
    std::erase_if(items, [&](const Item &item) { return item.uploaded && covers(part, *item.uploaded); });
    // A word of zero shows what is below it: black, as the buffer would.
    items.push_back({solid(part, {}), part});
    for (int x = 0; x < part.width; x += texture_page_extent) {
        const TextureArea piece = {part.x + x, part.y, std::min(part.width - x, texture_page_extent), part.height};
        DrawFace face = quad(piece);
        face.material.kind = SurfaceKind::Texture;
        face.material.color_mode = TextureColorMode::Raw;
        face.material.source = {static_cast<u16>(origin_x_ + piece.x), static_cast<u16>(origin_y_ + piece.y), 0, 0,
                                TextureFormat::Direct16};
        for (std::size_t i = 0; i < face.vertices.size(); ++i) {
            face.vertices[i].u = (i & 1) != 0 ? static_cast<float>(piece.width) / texture_uv_scale : 0;
            face.vertices[i].v = (i & 2) != 0 ? static_cast<float>(piece.height) / texture_uv_scale : 0;
        }
        items.push_back({face, part});
    }
    textures_.reset();
    forget_what_uploads_hide();
}

// A movie's frame comes in slices. Once they cover the buffer, what was there
// before would show only beside it, in the wider picture's margins.
void DisplayPicture::forget_what_uploads_hide() {
    const auto last_drawn = std::ranges::find_if(items_.rbegin(), items_.rend(),
                                                 [](const Item &item) { return !item.uploaded; });
    const auto first_upload = last_drawn.base();
    std::vector<TextureArea> slices;
    for (auto item = first_upload; item != items_.end(); ++item)
        if (item->uploaded && item->uploaded->y == 0 && item->uploaded->height == display_buffer_height)
            slices.push_back(*item->uploaded);
    std::ranges::sort(slices, {}, &TextureArea::x);
    int covered = 0;
    for (const TextureArea &slice : slices)
        if (slice.x <= covered)
            covered = std::max(covered, slice.x + slice.width);
    if (covered < width_)
        return;
    items_.erase(items_.begin(), first_upload);
    style_ = {};
}

void DisplayPicture::put_kept(u8 kept) { start({{}, kept}); }

void DisplayPicture::set_scene(Scene scene) {
    if (scene.camera || !scene.light_sets.empty())
        scene_ = std::move(scene);
}

std::vector<DrawFace> DisplayPicture::faces() const {
    std::vector<DrawFace> out;
    out.reserve(items_.size());
    const float scale = static_cast<float>(render_width) / static_cast<float>(width_);
    for (const Item &item : items_) {
        out.push_back(item.face);
        if (width_ != render_width)
            for (Vertex &corner : out.back().vertices)
                corner.x *= scale;
    }
    return out;
}
} // namespace kf::psx
