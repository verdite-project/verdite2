#include "vulkan_wait.h"

namespace kf {
namespace {
// Well inside the sound's lead over the device (about 90 ms), and long enough not to spin.
constexpr std::uint64_t tick_slice_ns = 2'000'000;
} // namespace

std::uint64_t wait_slice_ns(WaitTick tick) { return tick ? tick_slice_ns : UINT64_MAX; }

bool wait_for_fences(VkDevice device, std::span<const VkFence> fences, WaitTick tick) {
    for (;;) {
        const VkResult result =
            vkWaitForFences(device, static_cast<uint32_t>(fences.size()), fences.data(), VK_TRUE, wait_slice_ns(tick));
        if (result != VK_TIMEOUT || !tick)
            return result == VK_SUCCESS;
        tick();
    }
}
} // namespace kf
