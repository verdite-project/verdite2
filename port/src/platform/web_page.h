#ifndef KF_PLATFORM_WEB_PAGE_H
#define KF_PLATFORM_WEB_PAGE_H

#include <atomic>
#include <optional>
#include <string>

namespace kf {
struct WebRequest {
    std::string url; // https only, wherever it leads
    std::string accept;
    std::string user_agent;
};
struct WebAnswer {
    std::optional<std::string> body; // up to a megabyte
    std::string problem;             // when there is none; "" when it was given up
};
// Fetches it with the system's curl, which has the certificates and the proxy
// settings: Windows brings one, and nearly every Linux. Ten seconds at most, or
// until stop is set. Any thread but the game's, which it would hold up.
[[nodiscard]] WebAnswer fetch_web_page(const WebRequest &request, const std::atomic<bool> &stop);
} // namespace kf

#endif // KF_PLATFORM_WEB_PAGE_H
