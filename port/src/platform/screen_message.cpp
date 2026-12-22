#include <kf/platform/host.h>
#include <kf/platform/screen_message.h>
#include <kf/platform/screen_message_view.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace kf {
namespace {
constexpr std::uint64_t shown_for_ns = 3'000'000'000;

struct ScreenMessage {
    KfScreenMessageView view; // drawn by GAME
    std::uint64_t until_ns;   // host clock
};
ScreenMessage message;

// The next line's length: whole words, or a word cut where it must be.
std::size_t line_length(std::string_view text) {
    constexpr std::size_t most = KF_SCREEN_MESSAGE_COLUMNS;
    if (text.size() <= most)
        return text.size();
    const std::size_t space = text.rfind(' ', most);
    return space == std::string_view::npos || space == 0 ? most : space;
}
} // namespace

void screen_message(const std::string &title, const std::string &text) {
    std::string all = title + " - " + text;
    std::ranges::transform(all, all.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    for (std::size_t at = all.find(':'); at != std::string::npos; at = all.find(':', at))
        all.replace(at, 1, " -"); // the font has no colon
    message = {{}, host_clock_ns() + shown_for_ns};
    std::string_view left = all;
    while (!left.empty() && message.view.line_count < KF_SCREEN_MESSAGE_LINES) {
        const std::size_t length = line_length(left);
        std::memcpy(message.view.lines[message.view.line_count++], left.data(), length); // the rest stays zero
        left.remove_prefix(std::min(length + (length < left.size() && left[length] == ' '), left.size()));
    }
}
} // namespace kf

// Game thread: as GAME draws a frame. Not under turbo, where nobody reads and
// a message would only make two runs' frames differ.
extern "C" const KfScreenMessageView *kf_screen_message_view(void) {
    return !kf::host_turbo() && kf::message.view.line_count > 0 && kf::host_clock_ns() < kf::message.until_ns ? &kf::message.view : nullptr;
}
