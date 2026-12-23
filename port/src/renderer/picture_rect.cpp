#include <kf/renderer/picture_rect.h>

#include <cstdint>

namespace kf {
namespace {
constexpr std::int64_t aspect_width = 4, aspect_height = 3; // the console's picture, whatever its width in pixels

int columns(PictureShape shape) { return shape.display_width + 2 * shape.margin; }
} // namespace

PictureRect picture_rect(PictureShape shape, int window_width, int window_height) {
    if (window_width <= 0 || window_height <= 0 || shape.display_width <= 0 || shape.margin < 0)
        return {};
    const std::int64_t across = aspect_width * columns(shape), down = aspect_height * shape.display_width;
    int width = window_width, height = static_cast<int>(window_width * down / across);
    if (height > window_height) {
        height = window_height;
        width = static_cast<int>(window_height * across / down);
    }
    return {(window_width - width) / 2, (window_height - height) / 2, width, height};
}

std::optional<PicturePoint> picture_from_window(PictureShape shape, PictureRect rect, PicturePoint window) {
    const float right = static_cast<float>(rect.x + rect.width), bottom = static_cast<float>(rect.y + rect.height);
    // Written so that a point that is not a number is outside.
    const bool inside = window.x >= static_cast<float>(rect.x) && window.x < right &&
                        window.y >= static_cast<float>(rect.y) && window.y < bottom;
    if (!inside)
        return std::nullopt;
    return picture_plane_from_window(shape, rect, window);
}

PicturePoint picture_plane_from_window(PictureShape shape, PictureRect rect, PicturePoint window) {
    const float column = (window.x - static_cast<float>(rect.x)) * static_cast<float>(columns(shape)) /
                         static_cast<float>(rect.width);
    const float line = (window.y - static_cast<float>(rect.y)) * static_cast<float>(shape.display_height) /
                       static_cast<float>(rect.height);
    return {column - static_cast<float>(shape.margin), line};
}

PicturePoint window_from_picture(PictureShape shape, PictureRect rect, PicturePoint picture) {
    if (columns(shape) <= 0 || shape.display_height <= 0)
        return {static_cast<float>(rect.x), static_cast<float>(rect.y)};
    return {static_cast<float>(rect.x) + (picture.x + static_cast<float>(shape.margin)) *
                                             static_cast<float>(rect.width) / static_cast<float>(columns(shape)),
            static_cast<float>(rect.y) +
                picture.y * static_cast<float>(rect.height) / static_cast<float>(shape.display_height)};
}
} // namespace kf
