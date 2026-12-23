#ifndef KF_RENDERER_PICTURE_RECT_H
#define KF_RENDERER_PICTURE_RECT_H

// Where the picture sits in the window: the console's 4:3 over its display
// width, widened with the margins, as large as fits and centred. Whatever
// presents the picture uses this, and so does the pointer, the other way.

#include <optional>

namespace kf {
struct PictureShape {
    int display_width, display_height; // the console's display area, in its pixels
    int margin;                        // columns added each side of it
};
struct PictureRect {
    int x, y, width, height; // window pixels, y down
};
struct PicturePoint {
    float x, y;
};

// Empty (no width) when the window or the display has no size.
PictureRect picture_rect(PictureShape shape, int window_width, int window_height);
// A window point in the console's pixels: 0,0 is the display's first, so x is
// negative over the left margin. Empty when it is not over the picture.
std::optional<PicturePoint> picture_from_window(PictureShape shape, PictureRect rect, PicturePoint window);
// The same on the plane the picture is part of: also beside it, as for a drag
// that leaves it. The rect must have a size.
PicturePoint picture_plane_from_window(PictureShape shape, PictureRect rect, PicturePoint window);
PicturePoint window_from_picture(PictureShape shape, PictureRect rect, PicturePoint picture);
} // namespace kf

#endif // KF_RENDERER_PICTURE_RECT_H
