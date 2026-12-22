#ifndef KF_INTERFACE_NOTICES_H
#define KF_INTERFACE_NOTICES_H

// The notices at the top right, main's toasts: each slides in from the edge,
// stays five seconds and slides out, the newest at the bottom. This is when and
// where; the shell draws them. Times are any steady clock's milliseconds.

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kf {
class Notices {
public:
    static constexpr std::uint64_t slide_in_ms = 280, stay_ms = 5000, slide_out_ms = 220;
    static constexpr std::size_t most = 6; // more push the oldest out

    void add(std::string_view text, std::uint64_t now_ms);
    struct Shown {
        std::string_view text; // valid until the next call
        float in_place;        // 0 past the edge, to 1 in its place
    };
    // Those on show, oldest first; those done are forgotten.
    std::vector<Shown> at(std::uint64_t now_ms);
    bool empty() const { return notices_.empty(); }

private:
    struct Notice {
        std::string text;
        std::uint64_t since_ms;
    };
    std::vector<Notice> notices_;
};
} // namespace kf

#endif // KF_INTERFACE_NOTICES_H
