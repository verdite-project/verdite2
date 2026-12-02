#include <kf/platform/agent.h>
#include <kf/platform/death_reload.h>
#include <kf/platform/crash_report.h>
#include <kf/platform/conversation.h>
#include <kf/platform/cursor_memory.h>
#include <kf/platform/enemy_turn.h>
#include <kf/platform/gear_compare.h>
#include <kf/platform/bow_rumble.h>
#include <kf/platform/item_turn.h>
#include <kf/platform/fuzz.h>
#include <kf/platform/settings.h>
#include <kf/platform/host.h>

#include "../runtime/runtime.h"

#include <SDL3/SDL.h>

#include <csignal>
#include <string>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(__linux__) && !defined(__EMSCRIPTEN__)
#include <execinfo.h>
#include <unistd.h>

// KF_WATCHDOG=SECONDS prints the main thread's stack and exits when it expires;
// a diagnostic for stalls in unconverted library paths. Fatal signals are the
// crash report's (kf/platform/crash_report.h).
static void watchdog_expired(int) {
    void *frames[64];
    const int count = backtrace(frames, 64);
    const char *message = "kf2: watchdog expired\n";
    (void)!write(2, message, std::strlen(message));
    backtrace_symbols_fd(frames, count, 2);
    _exit(3);
}

static void start_watchdog() {
    if (const char *seconds = std::getenv("KF_WATCHDOG")) {
        std::signal(SIGALRM, watchdog_expired);
        alarm(static_cast<unsigned>(std::atoi(seconds)));
    }
}
#else
static void start_watchdog() {}
#endif

namespace kf::psx {
void set_saves_directory(const char *directory);
}

int main(int argc, char **argv) {
    const char *disc = std::getenv("KF_DISC");
    const char *saves = nullptr;
    const char *settings_path = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--disc") == 0 && i + 1 < argc)
            disc = argv[++i];
        else if (std::strcmp(argv[i], "--saves") == 0 && i + 1 < argc)
            saves = argv[++i];
        else if (std::strcmp(argv[i], "--settings") == 0 && i + 1 < argc)
            settings_path = argv[++i];
        else {
            const bool help = std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0;
            std::fprintf(help ? stdout : stderr,
                         "Usage: kings-field-2 [--disc IMAGE.cue|IMAGE.bin|IMAGE.iso] [--saves DIRECTORY]\n"
                         "                     [--settings FILE]\n"
                         "The disc defaults to KF_DISC; the settings to settings.json in the user folder.\n");
            return help ? 0 : 1;
        }
    }
    if (!disc) {
        std::fprintf(stderr, "Supply your King's Field II disc (SLUS-00158 or SLPS-00069) with --disc or KF_DISC.\n");
        return 1;
    }
    if (!kf::psx::disc_open(disc))
        return 1;
    if (!saves) {
        // The default card directory follows the platform's per-user data location.
        if (char *preference = SDL_GetPrefPath("KingsField2", "SLUS00158")) {
            static std::string directory;
            directory = std::string(preference) + "card";
            SDL_free(preference);
            saves = directory.c_str();
        } else {
            saves = "saves";
        }
    }
    if (!settings_path) {
        static std::string user_settings = "settings.json";
        if (char *preference = SDL_GetPrefPath("KingsField2", "SLUS00158")) {
            user_settings = std::string(preference) + "settings.json";
            SDL_free(preference);
        }
        settings_path = user_settings.c_str();
    }
    {
        // Crash reports go beside the user's settings.
        std::string folder;
        if (char *preference = SDL_GetPrefPath("KingsField2", "SLUS00158")) {
            folder = preference;
            SDL_free(preference);
        }
        kf::crash_report_install(folder);
    }
    for (const std::string &problem : kf::settings_load(settings_path))
        std::fprintf(stderr, "kf2: %s\n", problem.c_str());
    kf::death_reload_set_options(kf::settings().death_reload);
    kf::enemy_turn_set_options(kf::settings().enemy_turn);
    kf::cursor_memory_set_options(kf::settings().cursor_memory);
    kf::conversation_set_options(kf::settings().conversation);
    kf::item_turn_set_options(kf::settings().item_turn);
    kf::bow_rumble_set_options(kf::settings().bow_rumble);
    kf::gear_compare_set_options(kf::settings().gear_compare);
    kf::psx::set_saves_directory(saves);
    std::printf("kf2: memory card directory %s\n", saves);
    kf::fuzz_configure();
    if (!kf::host_start("King's Field II"))
        return 1;
    start_watchdog();
    kf::agent_start();
    kf::fuzz_start();
    kf::psx::programs_capture_initial_state();
    kf::psx::programs_run_boot();
    kf::host_shutdown();
    return 0;
}
