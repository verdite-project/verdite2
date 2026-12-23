#include <kf/platform/agent.h>
#include <kf/platform/area_map.h>
#include <kf/platform/crash_report.h>
#include <kf/platform/debug_tools.h>
#include <kf/platform/disc_choice.h>
#include <kf/platform/fuzz.h>
#include <kf/platform/language_choice.h>
#include <kf/platform/save_states.h>
#include <kf/platform/shortcuts.h>
#include <kf/platform/settings.h>
#include <kf/platform/settings_apply.h>
#include <kf/platform/host.h>
#include <kf/platform/update_check.h>
#include <kf/platform/user_folder.h>
#include <kf/platform/window_icon.h>
#include <kf/text/japanese_disc.h>
#include <kf/text/lettering.h>

#include <SDL3/SDL.h>

#include "../runtime/runtime.h"

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <future>
#include <span>
#include <string>
#include <string_view>
#include <system_error>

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

namespace {
constexpr const char *version = KF_VERSION; // MAJOR.MINOR.PATCH+commit: what a bug report should quote

struct StartOptions {
    std::string disc, card_folder, settings_file; // empty: the user folder's
};
enum class CommandLine { play, help, version, unknown };
struct StartRequest {
    CommandLine command = CommandLine::play;
    StartOptions options;
};

StartRequest read_command_line(std::span<char *const> arguments) {
    StartRequest request;
    if (const char *disc = std::getenv("KF_DISC"))
        request.options.disc = disc;
    for (std::size_t i = 1; i < arguments.size(); ++i) {
        const std::string_view name = arguments[i];
        std::string *value = name == "--disc"       ? &request.options.disc
                             : name == "--saves"    ? &request.options.card_folder
                             : name == "--settings" ? &request.options.settings_file
                                                    : nullptr;
        if (value && i + 1 < arguments.size())
            *value = arguments[++i];
        else if (name == "--help" || name == "-h")
            request.command = CommandLine::help;
        else if (name == "--version")
            request.command = CommandLine::version;
        else if (!name.empty() && !name.starts_with("-"))
            request.options.disc = name; // a desktop entry's %f, an image dropped on the program
        else
            request.command = CommandLine::unknown;
        if (request.command != CommandLine::play)
            break;
    }
    return request;
}

void print_usage(std::FILE *out) {
    std::fprintf(out, "Usage: verdite2 [[--disc] IMAGE.cue|IMAGE.bin|IMAGE.iso|IMAGE.chd] [--saves DIRECTORY]\n"
                      "                [--settings FILE]\n"
                      "       verdite2 --version\n"
                      "The disc defaults to KF_DISC, then to the one chosen before; without one the game asks.\n"
                      "The settings default to settings.json in the user folder: VERDITE2_DATA, else data/\n"
                      "beside a portable.txt, else the profile's.\n");
}

std::string whole_path(const std::string &path) {
    std::error_code error;
    const std::filesystem::path whole = std::filesystem::absolute(path, error);
    return error ? path : whole.string();
}

// The first start's language question; the answer is kept, so it is asked once.
// False when the player would rather quit.
bool ask_language() {
    const auto chosen =
        kf::choose_language({kf::ask_for_language, kf::ask_for_japanese_disc, kf::japanese_disc_problem});
    if (!chosen)
        return false;
    const auto problem = kf::settings_change([&](kf::Settings &s) {
        s.interface.language_asked = true;
        s.text.language = chosen->language;
        if (!chosen->japanese_disc.empty())
            s.text.japanese_disc = whole_path(chosen->japanese_disc);
    });
    if (problem)
        std::fprintf(stderr, "kf2: the language was not remembered: %s\n", problem->c_str());
    return true;
}

// The game's memory card icon, off the disc at path. KF_ICON=0 to 2 is another of its three frames, =off
// none; KF_ICON_INSTALL=0 keeps it out of the desktop's icons. What is returned waits for the desktop's part.
[[nodiscard]] std::future<void> show_icon(const std::string &path, const std::string &user_folder) {
    const char *asked = std::getenv("KF_ICON");
    const std::string_view which = asked ? asked : "";
    if (which == "off")
        return {};
    const auto opened = kf::DiscImage::open(path);
    const auto *disc = std::get_if<kf::DiscImage>(&opened);
    const int frame = which == "1" ? 1 : which == "2" ? 2 : 0;
    const auto icon = disc ? kf::card_icon_on(*disc, frame) : std::nullopt;
    if (!icon) {
        std::fprintf(stderr, "kf2: the disc's icon was not found: the window has none\n");
        return {};
    }
    kf::host_set_icon(*icon);
    const char *install = std::getenv("KF_ICON_INSTALL");
    if (install && std::string_view(install) == "0")
        return {};
    return kf::desktop_icon_publish(*icon, user_folder);
}

// Opens the disc that was named, or else the player's (kf/platform/disc_choice.h),
// which it remembers. Its path; nothing when there is none to play.
std::optional<std::string> open_disc(const std::string &named) {
    if (!named.empty()) {
        const auto problem = kf::psx::disc_open(named);
        if (problem)
            kf::tell_start_problem(*problem);
        return problem ? std::nullopt : std::optional(named);
    }
    // Only a player who is about to be asked for the disc is new; KF_SETUP=1 asks anyone.
    const char *setup = std::getenv("KF_SETUP");
    if (setup && std::string_view(setup) == "1" && !ask_language())
        return std::nullopt;
    const auto ask_for_disc = [](const std::string &problem) -> std::optional<std::string> {
        if (!kf::settings().interface.language_asked && !ask_language())
            return std::nullopt;
        return kf::ask_for_disc(problem);
    };
    const auto chosen = kf::choose_disc(kf::settings().disc_image, {kf::psx::disc_open, ask_for_disc});
    if (!chosen)
        return std::nullopt;
    if (!chosen->asked)
        return chosen->path;
    std::string path = whole_path(chosen->path);
    if (const auto problem = kf::settings_change([&](kf::Settings &s) { s.disc_image = path; }))
        std::fprintf(stderr, "kf2: the disc was not remembered: %s\n", problem->c_str());
    return path;
}
} // namespace

int main(int argc, char **argv) {
    const StartRequest request = read_command_line({argv, static_cast<std::size_t>(argc)});
    std::printf("Verdite2 %s\n", version);
    if (request.command == CommandLine::version)
        return 0;
    if (request.command != CommandLine::play) {
        const bool help = request.command == CommandLine::help;
        print_usage(help ? stdout : stderr);
        return help ? 0 : 1;
    }
    // The id is the desktop entry's name, by which Wayland finds the window's entry.
    if (!SDL_SetAppMetadata("Verdite2", version, "verdite2"))
        std::fprintf(stderr, "kf2: %s\n", SDL_GetError());
    const StartOptions &options = request.options;
    const kf::UserFolder folder = kf::user_folder();
    if (folder.problem) {
        kf::tell_start_problem(*folder.problem);
        return 1;
    }
    if (folder.portable)
        std::printf("kf2: portable: everything is kept in %s\n", folder.path.c_str());
    const std::string card_folder = options.card_folder.empty() ? folder.path + "card" : options.card_folder;
    const std::string settings_file = options.settings_file.empty() ? folder.path + "settings.json" : options.settings_file;
    kf::crash_report_install(folder.path, version);
    kf::save_states_start(folder.path);
    for (const std::string &problem : kf::settings_load(settings_file))
        std::fprintf(stderr, "kf2: %s\n", problem.c_str());
    const auto disc = open_disc(options.disc);
    if (!disc)
        return 1;
    kf::lettering_start(std::filesystem::path(settings_file).parent_path() / "fonts");
    kf::settings_on_change(kf::apply_settings);
    kf::debug_tools_start(kf::settings().debug, folder.path);
    if (const kf::TextOptions &text = kf::settings().text; text.language == kf::TextLanguage::japanese)
        kf::japanese_start(*disc, text.japanese_disc);
    kf::psx::set_saves_directory(card_folder.c_str());
    kf::shortcuts_start(card_folder);
    kf::area_map_start(card_folder);
    std::printf("kf2: memory card directory %s\n", card_folder.c_str());
    kf::fuzz_configure();
    if (!kf::host_start("King's Field II", folder.path))
        return 1;
    const std::future<void> desktop_icon = show_icon(*disc, folder.path);
    kf::update_check_start(folder.path, version);
    start_watchdog();
    kf::agent_start();
    kf::fuzz_start();
    kf::psx::programs_capture_initial_state();
    kf::psx::programs_run_boot();
    kf::host_shutdown();
    if (desktop_icon.valid())
        desktop_icon.wait();
    return 0;
}
