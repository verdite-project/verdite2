// "ui" on the agent channel (kf/platform/interface_commands.h).
#include <kf/platform/host.h>
#include <kf/platform/interface.h>
#include <kf/platform/interface_commands.h>

#include <SDL3/SDL.h>

#include <array>
#include <charconv>
#include <deque>
#include <optional>

namespace kf {
namespace {
constexpr const char *usage = "ui [open|close <window>] | [point <x> <y>] | [type <text>] | [snap <path.ppm>]";

std::string claim_name(InputClaim claim) {
    constexpr std::array<const char *, 3> names = {"none", "pointer", "all"};
    return names.at(static_cast<std::size_t>(claim));
}

std::string state() {
    std::string windows;
    for (const OpenWindow &window : interface_windows())
        windows += (windows.empty() ? "{" : ",{") + std::string("\"name\":") + verdite::json_quote(window.name) +
                   ",\"showing\":" + verdite::json_quote(window.showing) + "}";
    return verdite::json_ok("ui", ",\"claim\":" + verdite::json_quote(claim_name(interface_claim())) +
                                      ",\"windows\":[" + windows + "]");
}

std::optional<float> pixels(const std::string &text) {
    float number = 0;
    const char *end = text.data() + text.size();
    const auto read = std::from_chars(text.data(), end, number);
    return read.ec == std::errc{} && read.ptr == end && number >= 0 && number < 100000 ? std::optional(number)
                                                                                      : std::nullopt;
}

std::string open_window(verdite::AgentArgs args) {
    return interface_open(args[0]) ? state() : verdite::json_error("no window " + args[0] + ", or its feature is off");
}

std::string close_window(verdite::AgentArgs args) {
    return interface_close(args[0]) ? state() : verdite::json_error("no window " + args[0]);
}

// The mouse at a place in the window, in its pixels.
std::string point(verdite::AgentArgs args) {
    const auto x = pixels(args[0]), y = pixels(args[1]);
    if (!x || !y)
        return verdite::json_error(usage);
    host_point_window(*x, *y);
    return verdite::json_ok("ui");
}

std::string type(verdite::AgentArgs args) {
    static std::deque<std::string> typed; // SDL borrows the text until the event is handled
    typed.push_back(args[0]);
    if (typed.size() > 16)
        typed.pop_front();
    SDL_Event event{};
    event.type = SDL_EVENT_TEXT_INPUT;
    event.text.text = typed.back().c_str();
    if (!SDL_PushEvent(&event))
        return verdite::json_error(SDL_GetError());
    return verdite::json_ok("ui");
}

std::string snap(verdite::AgentArgs args) {
    if (!host_write_window(args[0].c_str()))
        return verdite::json_error("nothing is displayed, or " + args[0] + " cannot be written");
    return verdite::json_ok("ui", ",\"path\":" + verdite::json_quote(args[0]));
}

struct Verb {
    const char *name;
    std::size_t argument_count;
    std::string (*run)(verdite::AgentArgs);
};
constexpr std::array<Verb, 5> verbs = {
    {{"open", 1, open_window}, {"close", 1, close_window}, {"point", 2, point}, {"type", 1, type}, {"snap", 1, snap}}};

std::string do_ui(verdite::AgentArgs args) {
    if (args.empty())
        return state();
    for (const Verb &verb : verbs)
        if (args[0] == verb.name && args.size() == verb.argument_count + 1)
            return verb.run(args.subspan(1));
    return verdite::json_error(usage);
}
} // namespace

std::vector<verdite::AgentCommand> interface_commands() {
    return {{"ui", std::string(usage) + " - the port's own windows: open now, or open, close, move the mouse over "
                                        "them (window pixels; click clicks), type into a field, picture the whole window",
             do_ui}};
}
} // namespace kf
