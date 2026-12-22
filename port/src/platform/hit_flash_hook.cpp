// The hit flash's hooks and settings (kf/platform/hit_flash.h); the rule is in
// hit_flash.cpp, which tests on its own.
#include <kf/platform/game_hooks.h>
#include <kf/platform/hit_flash.h>
#include <kf/platform/host.h>

#include "../runtime/runtime.h"

namespace kf {
namespace {
// The light colours King's Field shows the world in when the player is hurt
// (its KF_GAME_COLOR_DAMAGE), a row a colour channel, 4096 as 1.
constexpr psx::LightColors damage_red = {{{3000, 1000, 4000}, {200, 70, 400}, {200, 70, 400}}};

HitFlashOptions options;
HitFlash flash;
s32 model_red_q12 = 0; // of the creature about to be drawn
} // namespace

void hit_flash_set_options(const HitFlashOptions &changed) { options = changed; }
void hit_flash_forget() { flash.forget(); }
} // namespace kf

// Game thread: render_scene_and_update_resources, for each creature slot.
extern "C" void kf_hook_creature_seen(int slot, int live, int health) {
    constexpr std::uint64_t ns_per_ms = 1000000;
    if (!kf::options.enabled)
        return;
    kf::model_red_q12 = kf::flash.see(static_cast<std::size_t>(slot), {live != 0, static_cast<kf::u16>(health)},
                                      kf::host_clock_ns() / ns_per_ms);
}

// Game thread: the same routine, past its creatures.
extern "C" void kf_hook_creatures_drawn(void) { kf::model_red_q12 = 0; }

// Game thread: render_world_model, its light set.
extern "C" void kf_hook_world_model_lit(void) {
    if (kf::model_red_q12 > 0)
        kf::psx::geometry_blend_light_colors(kf::damage_red, kf::model_red_q12);
}

// Game thread: actor_load_records.
extern "C" void kf_hook_creatures_loaded(void) { kf::hit_flash_forget(); }
