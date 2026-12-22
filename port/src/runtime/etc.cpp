#include <kf/platform/agent.h>
#include <kf/platform/fuzz.h>
#include <kf/platform/map_key.h>
#include <kf/platform/game_hooks.h>
#include "runtime.h"

#include <kf/platform/host.h>
#include <kf/psx/sdk.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

// Vertical-blank timing and digital pads on the shared host clock.

namespace kf::psx {
namespace {
std::uint64_t last_vblank;
std::uint64_t vblank_count;

// KF_PAD_SCRIPT="TICK:MASK,..." holds hexadecimal pad masks from each listed
// 60 Hz host-clock tick, for repeatable diagnostic runs without a keyboard.
u_int scripted_pad() {
    static const char *script = std::getenv("KF_PAD_SCRIPT");
    if (!script)
        return 0;
    u_int mask = 0;
    const char *cursor = script;
    while (*cursor) {
        char *end = nullptr;
        const auto frame = std::strtoull(cursor, &end, 10);
        if (!end || *end != ':')
            break;
        const auto value = std::strtoul(end + 1, &end, 16);
        if (frame > kf::host_clock_tick())
            break;
        mask = value;
        cursor = *end == ',' ? end + 1 : end;
        if (!*end)
            break;
    }
    return mask;
}
unsigned pad_reads_since_vblank;
constexpr unsigned busy_pad_read_threshold = 256;
}
void note_vblank_wait() { pad_reads_since_vblank = 0; }
}

using namespace kf::psx;

extern "C" {
int VSync(int mode) {
    if (mode < 0)
        return static_cast<int>(kf::host_clock_tick());
    if (mode == 1)
        return 0;
    const unsigned frames = mode == 0 ? 1u : static_cast<unsigned>(mode);
    gpu_present();
    sound_update();
    // Wait for the requested number of vertical blanks after the previous wait.
    const auto now = kf::host_clock_tick();
    auto target = last_vblank + frames;
    if (target <= now || target > now + frames)
        target = now + 1;
    kf::host_wait_until_tick(target);
    // The interrupt came at every blank, those the game worked through too: a slow picture
    // does not slow the world. After a longer stop (a load) no more than an update's are made up.
    constexpr std::uint64_t made_up_blanks = 4;
    const std::uint64_t passed = std::clamp<std::uint64_t>(target - std::min(last_vblank, target), 1, made_up_blanks);
    last_vblank = target;
    for (std::uint64_t blank = 0; blank < passed; ++blank) {
        ++vblank_count;
        interrupt_raise(event_class_vsync_counter, event_spec_interrupt);
        interrupts_dispatch();
    }
    note_vblank_wait();
    return static_cast<int>(target);
}

void ResetCallback(void) {}

u_int PadInit(int) { return 1; }

u_int PadRead(int) {
    // Some original waits spin on the pad without a vertical-blank wait.
    if (++pad_reads_since_vblank > busy_pad_read_threshold)
        kf::host_idle_ns(1'000'000);
    const u_int buttons = kf::host_read_pad() | kf::map_key_buttons() | kf::agent_buttons() | kf::fuzz_buttons() | scripted_pad();
    static const bool trace = std::getenv("KF_TRACE") != nullptr;
    static u_int previous;
    if (trace && buttons != previous)
        std::fprintf(stderr, "kf2: pad %04lx\n", buttons);
    previous = buttons;
    return buttons;
}

void PadStop(void) {}
}

// Game thread: GAME, as an update ends. KF_UPDATE_VBLANKS=2 is the most the game's code allows.
extern "C" int kf_hook_update_vblanks(void) {
    static const int asked = [] {
        const char *value = std::getenv("KF_UPDATE_VBLANKS");
        const int parsed = value ? std::atoi(value) : 0;
        return parsed >= 1 && parsed <= 60 ? parsed : 4;
    }();
    return asked;
}

// Game thread: END.EXE's last spin (work/src/end/main.cpp).
extern "C" void kf_hook_program_idle(void) { VSync(0); }
