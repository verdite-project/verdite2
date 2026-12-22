#ifndef KF_PSX_DRAWING_H
#define KF_PSX_DRAWING_H
// How the graphics library hands the programs' drawing to the renderer.
// Game thread.

#include <optional>

namespace kf {
struct DrawingOptions {
    // GAME's faces are placed in the world (scene_recorder.h), for all that draws them as more
    // than flat shapes on the screen. Off, packets are drawn as they are.
    bool in_world = false;
    bool perspective = false; // in_world's textures in perspective; the depth buffer needs it
    bool subpixel = false;    // in_world's corners keep their fractions
    // Pictures are drawn between updates, from where the view has turned to since: what it can turn
    // to is drawn too, and a face seen from only one of two updates' places.
    bool between_updates = false;
    bool blend_tiles = true;  // the light and fog of a map tile blend into those around it
    bool waves = false;       // the water swells; in_world's
    bool tell_water = false;  // the water is told apart from the rest (DrawFace::water); in_world's
    // What the water mirrors is drawn too, where the view itself does not show it; in_world's.
    bool reflections = false;
    bool effect_lights = false; // glowing effects light the world (effect_lights.h); in_world's
    bool dither = true;       // the console's, where the picture has 15-bit colour
};
// From the next packet drawn.
void drawing_set_options(const DrawingOptions &options);
// The height at rest, in the world (down is more), of the water that mirrors in the picture being
// drawn; none: none does.
[[nodiscard]] std::optional<float> drawing_mirror_height();
} // namespace kf

#endif // KF_PSX_DRAWING_H
