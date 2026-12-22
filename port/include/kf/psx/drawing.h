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
    bool blend_tiles = true;  // the light and fog of a map tile blend into those around it
    bool dither = true;       // the console's, where the picture has 15-bit colour
};
// From the next packet drawn.
void drawing_set_options(const DrawingOptions &options);
} // namespace kf

#endif // KF_PSX_DRAWING_H
