#include <kf/audio/positional.h>

#include <kf/platform/game_hooks.h>

#include <cstdio>
#include <cstdlib>
#include <optional>
#include <vector>

namespace kf {
namespace {
struct State {
    PositionalMode mode = SoundOptions{}.positional;
    Listener listener;
    std::optional<SoundSource> placing; // between GAME's begin and end
    std::vector<PlacedVoice> playing;
};
State state;

bool place(const PlacedVoice &placed) {
    if (!sound_voice_place(placed.voice, spatial_target(state.mode, placed.source, state.listener), placed.asked_volume))
        return false;
    state.playing.push_back(placed);
    return true;
}

// KF_POSAUDIO_PROBE=1: each placed sound's direction beside the game's own pan.
void report(const PlacedVoice &placed, int left, int right) {
    static const bool wanted = std::getenv("KF_POSAUDIO_PROBE") != nullptr;
    if (!wanted)
        return;
    const SoundDirection from = sound_direction(placed.source, state.listener);
    std::fprintf(stderr, "positional: voice %u volume %d%s, game L %d R %d, port left %+.2f ahead %+.2f\n", placed.voice,
                 placed.source.volume, placed.source.on_other_layer ? " other layer" : "", left, right,
                 static_cast<double>(from.left), static_cast<double>(from.ahead));
}
} // namespace

void positional_set_mode(PositionalMode mode) {
    state.mode = mode;
    if (mode != PositionalMode::original)
        return;
    for (const PlacedVoice &placed : state.playing)
        sound_voice_unplace(placed.voice);
    state.playing.clear();
}

void positional_voice_keyed(SoundVoice voice, int left, int right) {
    if (!state.placing || state.mode == PositionalMode::original)
        return;
    const PlacedVoice placed{voice, *state.placing, left + right};
    if (place(placed))
        report(placed, left, right);
}

PlacedSounds positional_sounds() { return {state.listener, state.playing}; }

void positional_put_back(const PlacedSounds &sounds) {
    state.listener = sounds.listener;
    state.playing.clear();
    if (state.mode == PositionalMode::original)
        return;
    for (const PlacedVoice &placed : sounds.voices)
        place(placed);
}
} // namespace kf

extern "C" void kf_hook_spatial_sound_begin(int x, int y, int z, int volume, int fade_distance, int other_layer) {
    kf::state.placing = {{x, y, z}, volume, fade_distance, other_layer != 0};
}

extern "C" void kf_hook_spatial_sound_end(void) { kf::state.placing.reset(); }

extern "C" void kf_hook_listener_moved(int x, int y, int z, int yaw) {
    kf::state.listener = {{x, y, z}, yaw};
    std::erase_if(kf::state.playing, [](const kf::PlacedVoice &placed) {
        return !kf::sound_voice_aim(placed.voice,
                                    kf::spatial_target(kf::state.mode, placed.source, kf::state.listener));
    });
}
