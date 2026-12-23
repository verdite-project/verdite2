#ifndef KF_RENDERER_VULKAN_PASS_TIMER_H
#define KF_RENDERER_VULKAN_PASS_TIMER_H
// The GPU's own time for each pass of a frame, by timestamps written between
// them and read once the frame's fence has been waited for, so timing waits for
// nothing.
#include "vulkan_device.h"

#include <kf/renderer/backend.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace kf {
class PassTimer {
    struct Key {
        explicit Key() = default;
    };

public:
    PassTimer(Key, const VulkanDevice &device, double ns_per_tick, std::uint64_t tick_mask);
    // Null if the GPU's queue keeps no time, or on failure.
    static std::unique_ptr<PassTimer> create(const VulkanDevice &device, std::uint32_t frames_in_flight);
    ~PassTimer();
    PassTimer(const PassTimer &) = delete;
    PassTimer &operator=(const PassTimer &) = delete;

    // The frame in slot is timed as number, from here on.
    void begin(VkCommandBuffer commands, std::uint32_t slot, std::uint64_t number);
    // What was recorded since the last mark was pass's. Nothing for a frame that is not timed.
    void mark(VkCommandBuffer commands, GpuPass pass);
    // The frame's commands went to the GPU, so there will be times to take.
    void submitted();
    // The slot's last frame, once, if it was timed. Its fence has been waited for.
    std::optional<PassTimes> take(std::uint32_t slot);

private:
    static constexpr std::uint32_t most_marks = 12;
    struct Slot {
        VkQueryPool queries = VK_NULL_HANDLE;
        std::uint64_t number = 0;
        std::vector<GpuPass> marks; // of a submitted frame; empty: nothing to take
    };
    VkDevice device_;
    double ns_per_tick_;
    std::uint64_t tick_mask_;
    std::vector<Slot> slots_;
    Slot *current_ = nullptr;    // the frame being timed
    std::vector<GpuPass> marks_; // its own so far
};
} // namespace kf

#endif // KF_RENDERER_VULKAN_PASS_TIMER_H
