#include <kf/renderer/backend.h>
#include <kf/renderer/frontend.h>

#include "batch_thread.h"
#include "frame_batch.h"
#include "light_sets.h"
#include "view_smoothing.h"

#include <algorithm>
#include <cstdio>
#include <span>
#include <utility>
#include <vector>

namespace kf {
namespace {
constexpr int maximum_scale = 16;

// What an update brings besides its faces, kept while they are batched.
struct UpdateExtras {
    FrameStyle style;
    std::optional<CameraPose> camera;
    SVECTOR look_applied{};
    std::vector<LightSet> light_sets;
    std::vector<PartMove> parts;
    TextureWords textures;
    WaterTime water;
    std::optional<float> mirror_height;
    std::vector<PointLight> point_lights;
};

struct Frontend {
    std::unique_ptr<RenderBackend> backend;
    PictureOptions options;            // as the settings asked; drawn_options() is what draws
    TextureStore textures;
    std::uint64_t textures_seen = 0;   // TextureWords::generation the layers were decoded from
    bool layers_lost = true;           // the backend holds no layers yet
    u8 next_kept = 0;                  // the slot kept longest ago
    BatchThread batching;
    UpdateExtras batched_extras;       // of the update batching holds
    ViewSmoothing smoothing;
    std::vector<LightSet> light_sets;
    WaterTime water;
    std::optional<float> mirror_height;
    std::vector<PointLight> point_lights;
    std::vector<u16> light_set_parts;   // light_set_parts of the last update
    int logical_width = render_width;
    int scale = 1;
    WaitTick wait_tick = nullptr;
};
Frontend frontend;

PictureOptions drawn_options() { return frontend.backend->drawable(frontend.options); }

// The depth cue of a world update; a 2D one has none to apply.
DepthCue depth_cue(const std::optional<CameraPose> &camera) {
    DepthCue cue;
    if (!camera)
        return cue;
    cue.world = true;
    cue.projection_distance = camera->projection.distance;
    return cue;
}

// Sub-pixel pictures see the world through the exact view rotation; whole-pixel
// ones keep the game's own, as drawn, unless smoothing reprojects them anyway.
ShownView shown_view(const PictureOptions &options, std::uint64_t now_ns, const SVECTOR &pending_look) {
    if (options.smoothing)
        return frontend.smoothing.view_at(now_ns, pending_look);
    if (options.subpixel)
        return frontend.smoothing.view_exact();
    return frontend.smoothing.view_as_drawn();
}

void upload_new_layers(std::span<const LayerUpload> uploads, const TextureWords &textures) {
    if (!textures.words)
        return;
    for (const LayerUpload &upload : uploads) {
        Image texels{};
        if (!texture_decode(&texels, upload.source, *textures.words)) {
            std::fprintf(stderr, "[renderer] cannot decode texture page %u,%u\n", upload.source.x, upload.source.y);
            continue;
        }
        frontend.backend->upload_layer(upload.layer, texels);
    }
}

// The batched update becomes the one every present draws, as received at at_ns.
void show_update(const BatchResult &result, std::uint64_t at_ns) {
    const UpdateExtras &extras = frontend.batched_extras;
    upload_new_layers(result.uploads, extras.textures);
    frontend.backend->upload_frame(result.batch.vertices, result.batch.runs, extras.style, depth_cue(extras.camera));
    frontend.smoothing.take_update(extras.camera, extras.look_applied, extras.parts, at_ns);
    frontend.light_sets = extras.light_sets;
    frontend.light_set_parts = result.light_set_parts;
    frontend.water = extras.water;
    frontend.mirror_height = extras.mirror_height;
    frontend.point_lights = extras.point_lights;
}

// Shows the batched update once it is ready: received now, as the frames shown keep their rhythm.
void show_update_if_batched(std::uint64_t now_ns) {
    if (std::optional<BatchResult> result = frontend.batching.take_if_done())
        show_update(*result, now_ns);
}

// Waits for the update being batched, if any, and shows it as received at at_ns.
void show_update_when_batched(std::uint64_t at_ns) {
    if (std::optional<BatchResult> result = frontend.batching.finish())
        show_update(*result, at_ns);
}

// While an update is batched, the one shown is the one before it: it turns by
// the look the batched one took too, or the view would step back until it shows.
SVECTOR look_beyond_shown(const SVECTOR &pending_look) {
    if (!frontend.batching.in_hand())
        return pending_look;
    const SVECTOR &taken = frontend.batched_extras.look_applied;
    return {static_cast<s16>(pending_look.vx + taken.vx), static_cast<s16>(pending_look.vy + taken.vy),
            static_cast<s16>(pending_look.vz + taken.vz), 0};
}
} // namespace

bool renderer_start(std::unique_ptr<RenderBackend> backend) {
    if (!backend)
        return false;
    frontend.batching.finish();   // its layers were for the backend before
    frontend.backend = std::move(backend);
    frontend.backend->set_wait_tick(frontend.wait_tick);
    frontend.layers_lost = true;
    frontend.backend->set_options(drawn_options());
    return frontend.backend->set_target(frontend.logical_width, frontend.scale);
}

void renderer_set_wait_tick(WaitTick tick) {
    frontend.wait_tick = tick;
    if (frontend.backend)
        frontend.backend->set_wait_tick(tick);
}

void renderer_stop() {
    frontend.batching.finish();
    frontend.backend.reset();
}

std::string renderer_description() {
    if (!frontend.backend)
        return "none";
    return std::string(frontend.backend->name()) + ": " + frontend.backend->gpu();
}

void renderer_set_options(const PictureOptions &options) {
    frontend.options = options;
    if (frontend.backend)
        frontend.backend->set_options(drawn_options());
}

bool renderer_set_target(int logical_width, int scale) {
    if (logical_width < render_width || scale < 1 || scale > maximum_scale)
        return false;
    logical_width += logical_width & 1;   // the original columns stay centred
    if (frontend.backend && !frontend.backend->set_target(logical_width, scale))
        return false;
    frontend.logical_width = logical_width;
    frontend.scale = scale;
    return true;
}

int renderer_extra_columns() { return (frontend.logical_width - render_width) / 2; }

TextureStore &renderer_textures() { return frontend.textures; }

void renderer_submit(const GameFrame &frame, std::uint64_t at_ns) {
    if (!frontend.backend)
        return;
    show_update_when_batched(at_ns);   // the update before, if no present showed it yet
    std::optional<std::vector<TextureArea>> texture_changes;
    if (!frontend.layers_lost)
        texture_changes = frontend.textures.changes(frontend.textures_seen, frame.textures.generation);
    frontend.layers_lost = false;
    frontend.textures_seen = frame.textures.generation;
    const PictureOptions options = drawn_options();
    BatchRules rules;
    rules.depth_buffer = options.depth_buffer;
    if (frame.camera)
        rules.near_clip = frame.camera->projection;
    rules.subpixel = options.subpixel;
    rules.part_count = frame.parts.size();
    rules.light_set_count = frame.light_sets.size();
    UpdateExtras &extras = frontend.batched_extras;
    extras.style = frame.style;
    extras.camera = frame.camera;
    extras.look_applied = frame.look_applied;
    extras.textures = frame.textures;
    extras.water = frame.water;
    extras.mirror_height = frame.mirror_height;
    const auto lights = frame.point_lights.first(std::min(frame.point_lights.size(), most_point_lights));
    extras.point_lights.assign(lights.begin(), lights.end());
    extras.light_sets.assign(frame.light_sets.begin(), frame.light_sets.end());
    extras.parts.assign(frame.parts.begin(), frame.parts.end());
    frontend.batching.start({frame.faces, frame.parts, rules, std::move(texture_changes)});
    // A smoothed world update is shown by the first present after it is batched;
    // any other is the very next picture, so it is waited for.
    if (!options.smoothing || !frame.camera)
        show_update_when_batched(at_ns);
}

namespace {
// Shows the last submitted frame from shown: hands the backend's FrameView to draw.
template <typename Draw> void with_view(const PictureOptions &options, const ShownView &shown, Draw draw) {
    const std::span<const u16> parts = shown.reproject ? std::span<const u16>{frontend.light_set_parts} : std::span<const u16>{};
    const std::vector<ShownLightSet> light_sets = shown_light_sets(frontend.light_sets, parts, shown.motions);
    const std::vector<ShownPointLight> point_lights =
        shown_point_lights(frontend.point_lights, shown.carry, shown.camera_to_world, shown.camera_world);
    draw(FrameView{shown.motions, shown.carry, shown.reproject, !options.subpixel, shown.projection_distance,
                   shown.center_x, shown.center_y, shown.camera_to_world, shown.camera_world, light_sets,
                   frontend.water.seconds - shown.carry * frontend.water.since_update, frontend.mirror_height,
                   point_lights});
}
} // namespace

void renderer_present(std::uint64_t now_ns, const SVECTOR &pending_look, int window_width, int window_height,
                      const verdite::ui::Frame *ui) {
    if (!frontend.backend)
        return;
    show_update_if_batched(now_ns);
    const PictureOptions options = drawn_options();
    with_view(options, shown_view(options, now_ns, look_beyond_shown(pending_look)),
              [&](const FrameView &view) { frontend.backend->present(view, window_width, window_height, ui); });
}

void renderer_draw() {
    if (!frontend.backend)
        return;
    if (std::optional<BatchResult> result = frontend.batching.finish())
        show_update(*result, 0);
    const PictureOptions options = drawn_options();
    with_view(options, options.subpixel ? frontend.smoothing.view_exact() : frontend.smoothing.view_as_drawn(),
              [](const FrameView &view) { frontend.backend->draw(view); });
}

void renderer_copy_next_present() {
    if (frontend.backend)
        frontend.backend->copy_next_present();
}

std::optional<Image> renderer_take_window_copy() {
    return frontend.backend ? frontend.backend->take_window_copy() : std::nullopt;
}

void renderer_note_next_present(const PresentNote &note) {
    if (frontend.backend)
        frontend.backend->note_next_present(note);
}

std::vector<PassTimes> renderer_take_pass_times() {
    return frontend.backend ? frontend.backend->take_pass_times() : std::vector<PassTimes>{};
}

std::uint64_t renderer_take_waited_ns() { return frontend.backend ? frontend.backend->take_waited_ns() : 0; }

void renderer_record_pictures(const PictureRecording &wanted) {
    if (frontend.backend)
        frontend.backend->record_pictures(wanted);
}

std::vector<std::uint64_t> renderer_hold_recorded() {
    return frontend.backend ? frontend.backend->hold_recorded() : std::vector<std::uint64_t>{};
}

std::optional<Image> renderer_read_recorded(std::uint64_t number) {
    return frontend.backend ? frontend.backend->read_recorded(number) : std::nullopt;
}

void renderer_resume_recording() {
    if (frontend.backend)
        frontend.backend->resume_recording();
}

std::optional<Image> renderer_capture() {
    if (!frontend.backend)
        return std::nullopt;
    return frontend.backend->capture();
}

std::optional<u8> renderer_keep_picture() {
    const u8 slot = frontend.next_kept;
    if (!frontend.backend || !frontend.backend->keep(slot))
        return std::nullopt;
    frontend.next_kept = static_cast<u8>((slot + 1) % kept_picture_count);
    return slot;
}

bool renderer_replace_kept(u8 slot) { return frontend.backend && frontend.backend->keep(slot); }
} // namespace kf
