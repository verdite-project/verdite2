#include <kf/platform/agent.h>
#include <kf/platform/crash_report.h>
#include <kf/platform/debug_tools.h>
#include <kf/platform/fuzz.h>
#include <kf/platform/settings.h>
#include <kf/platform/settings_apply.h>
#include <kf/platform/host.h>
#include <kf/platform/user_folder.h>

#include "../runtime/runtime.h"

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
                         "The disc defaults to KF_DISC; the settings to settings.json in the user folder.\n"
                         "The user folder is VERDITE2_DATA, else data/ beside a portable.txt, else the profile's.\n");
            return help ? 0 : 1;
        }
    }
    if (!disc) {
        std::fprintf(stderr, "Supply your King's Field II disc (SLUS-00158 or SLPS-00069) with --disc or KF_DISC.\n");
        return 1;
    }
    if (!kf::psx::disc_open(disc))
        return 1;
    const kf::UserFolder folder = kf::user_folder();
    if (folder.problem) {
        std::fprintf(stderr, "kf2: %s\n", folder.problem->c_str());
        return 1;
    }
    if (folder.portable)
        std::printf("kf2: portable: everything is kept in %s\n", folder.path.c_str());
    const std::string card_folder = saves ? saves : folder.path + "card";
    const std::string settings_file = settings_path ? settings_path : folder.path + "settings.json";
    kf::crash_report_install(folder.path);
    for (const std::string &problem : kf::settings_load(settings_file))
        std::fprintf(stderr, "kf2: %s\n", problem.c_str());
    kf::settings_on_change(kf::apply_settings);
    kf::debug_tools_start(kf::settings().debug, folder.path);
    kf::psx::set_saves_directory(card_folder.c_str());
    std::printf("kf2: memory card directory %s\n", card_folder.c_str());
    kf::fuzz_configure();
    if (!kf::host_start("King's Field II", user_folder))
        return 1;
    start_watchdog();
    kf::agent_start();
    kf::fuzz_start();
    kf::psx::programs_capture_initial_state();
    kf::psx::programs_run_boot();
    kf::host_shutdown();
    return 0;
}
