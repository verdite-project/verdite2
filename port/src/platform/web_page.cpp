#include "web_page.h"

#include <SDL3/SDL.h>

#include <array>
#include <cstdlib>
#include <memory>

namespace kf {
namespace {
constexpr std::size_t largest_page = 1 << 20;

struct ProcessCloser {
    void operator()(SDL_Process *process) const { SDL_DestroyProcess(process); }
};
using Process = std::unique_ptr<SDL_Process, ProcessCloser>;

std::string curl_program() {
#ifdef _WIN32
    // By its place: a bare name is looked for in the current folder too.
    if (const char *windows = std::getenv("SystemRoot"))
        return std::string(windows) + "\\System32\\curl.exe";
#endif
    return "curl";
}

Process start_curl(const WebRequest &request) {
    const std::string program = curl_program(), accept = "Accept: " + request.accept;
    // -q first: the user's own curlrc stays out of it.
    const std::array<const char *, 20> arguments = {program.c_str(), "-q",
                                                    "--silent",      "--show-error",
                                                    "--fail",        "--location",
                                                    "--proto",       "=https",
                                                    "--proto-redir", "=https",
                                                    "--max-time",    "10",
                                                    "--user-agent",  request.user_agent.c_str(),
                                                    "--header",      accept.c_str(),
                                                    "--url",         request.url.c_str(),
                                                    nullptr};
    const SDL_PropertiesID how = SDL_CreateProperties();
    SDL_SetPointerProperty(how, SDL_PROP_PROCESS_CREATE_ARGS_POINTER,
                           static_cast<void *>(const_cast<const char **>(arguments.data())));
    SDL_SetNumberProperty(how, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(how, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    Process process(SDL_CreateProcessWithProperties(how));
    SDL_DestroyProperties(how);
    return process;
}
} // namespace

WebAnswer fetch_web_page(const WebRequest &request, const std::atomic<bool> &stop) {
    const Process process = start_curl(request);
    SDL_IOStream *output = process ? SDL_GetProcessOutput(process.get()) : nullptr;
    if (!output)
        return {std::nullopt, SDL_GetError()};
    std::string body;
    std::array<char, 4096> part{};
    for (;;) {
        if (stop || body.size() > largest_page) {
            SDL_KillProcess(process.get(), true);
            return {std::nullopt, stop ? "" : "the answer is too long"};
        }
        const std::size_t read = SDL_ReadIO(output, part.data(), part.size());
        body.append(part.data(), read);
        if (read > 0)
            continue;
        if (SDL_GetIOStatus(output) != SDL_IO_STATUS_NOT_READY)
            break; // its end
        constexpr Uint32 look_again_ms = 20;
        SDL_Delay(look_again_ms);
    }
    int exit_code = -1;
    if (!SDL_WaitProcess(process.get(), true, &exit_code) || exit_code != 0) // body: what curl says went wrong
        return {std::nullopt, body.empty() ? "curl failed" : body.substr(0, body.find_first_of("\r\n"))};
    return {std::move(body), ""};
}
} // namespace kf
