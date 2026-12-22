#ifndef KF_PSX_DRAWING_H
#define KF_PSX_DRAWING_H
// How the graphics library hands the programs' drawing to the renderer.
// Game thread.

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
    bool waves = false;       // the water swells, and is told apart for its ripples; in_world's
    bool dither = true;       // the console's, where the picture has 15-bit colour
};
// From the next packet drawn.
void drawing_set_options(const DrawingOptions &options);
} // namespace kf

#endif // KF_PSX_DRAWING_H
