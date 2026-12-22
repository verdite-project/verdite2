#ifndef KF_RENDERER_VULKAN_WAIT_H
#define KF_RENDERER_VULKAN_WAIT_H
// Waiting for the GPU or the display in slices, running the host's WaitTick between them, so a
// long wait (a GPU-bound frame, a compositor holding the swapchain's images) does not stall what
// the host keeps going on the game thread: its sound is mixed there, a few milliseconds ahead.
#include <kf/renderer/backend.h>

#include <volk.h>

#include <cstdint>
#include <span>

namespace kf {
// One slice of a wait: a few milliseconds with a tick to run, else no limit.
std::uint64_t wait_slice_ns(WaitTick tick);
// Waits for every fence, running tick between slices. False if the wait failed.
[[nodiscard]] bool wait_for_fences(VkDevice device, std::span<const VkFence> fences, WaitTick tick);
} // namespace kf

#endif // KF_RENDERER_VULKAN_WAIT_H
