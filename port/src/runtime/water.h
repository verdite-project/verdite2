#ifndef KF_RUNTIME_WATER_H
#define KF_RUNTIME_WATER_H
// GAME's water: which faces are water, and the swell that moves the map's. It runs on the world's own
// time, a step with every picture of the world, so it stops when the world does. Game thread.

#include "scene_recorder.h"
#include "water_field.h"

#include <kf/renderer/faces.h>
#include <kf/renderer/frontend.h>

#include <optional>
#include <vector>

namespace kf::psx {
// Whether GAME's map is read for the swell.
enum class WaterMap : u8 { leave, read };

class Water {
public:
    // A picture of the world is about to be drawn. Its map is read again when it is another.
    void begin_picture(WaterMap map);
    // Whether face shows water: see-through, its texture the one GAME scrolls for it in a cool palette
    // (the lava is the same one in a warm palette), and part of the map or of a level model. A slime's
    // skin and a crystal's are that texture too.
    [[nodiscard]] bool shows(const DrawFace &face, const SceneFace &scene);
    // Moves a water face's corners with the swell, as camera sees them.
    void swell(DrawFace &face, const SceneFace &scene, const CameraPose &camera, SceneDetail detail) const;
    // How far the water's time has run, for the picture begun last.
    [[nodiscard]] WaterTime time() const;

    [[nodiscard]] u32 pictures() const { return pictures_; }
    void set_pictures(u32 pictures) { pictures_ = pictures; }

private:
    struct Judged {
        TextureSource source;
        bool cool;
    };
    [[nodiscard]] bool water_texture(const TextureSource &source, BlendMode blend, float u, float v);
    [[nodiscard]] bool cool_palette(const TextureSource &source);
    [[nodiscard]] bool palettes_changed() const;
    void read_map();

    u32 pictures_ = 0;
    std::uint64_t map_ = 0; // kf_game_map_stamp of field_'s
    WaterField field_;
    std::vector<Judged> judged_; // the palettes field_ was worked out by, and the faces since
};

// GAME's.
Water &water();
} // namespace kf::psx

#endif // KF_RUNTIME_WATER_H
