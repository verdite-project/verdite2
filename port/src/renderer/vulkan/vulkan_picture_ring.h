#ifndef KF_RENDERER_VULKAN_PICTURE_RING_H
#define KF_RENDERER_VULKAN_PICTURE_RING_H
// The last pictures shown, kept on the GPU as the layers of one image for the
// flash recorder: a scaled copy of each goes in with the frame's own commands,
// and they are read back only when asked for.
#include "../picture_ring_size.h"
#include "vulkan_device.h"
#include "vulkan_resources.h"

#include <kf/renderer/frontend.h>

#include <cstdint>
#include <optional>
#include <vector>

namespace kf {
class PictureRing {
public:
    explicit PictureRing(const VulkanDevice &device);

    // Makes room for the last seconds of a window this size, forgetting the
    // pictures if that changes the ring. The caller has waited for the frames
    // that write it. False: there is no ring now.
    [[nodiscard]] bool fit(const PictureRecording &wanted, VkExtent2D window);
    // Whether fit would leave it as it is.
    bool fits(const PictureRecording &wanted, VkExtent2D window) const;

    // Copies source, in TRANSFER_SRC_OPTIMAL, in as picture number, over the oldest once it is full.
    void record(VkCommandBuffer commands, VkImage source, std::uint64_t number);
    // The numbers of the pictures held, oldest first.
    std::vector<std::uint64_t> numbers() const;
    // One of them; the caller has waited for the frame that wrote it.
    std::optional<Image> read(std::uint64_t number);

private:
    PictureRingSize wanted_size(const PictureRecording &wanted, VkExtent2D window) const;

    const VulkanDevice &device_;
    std::uint64_t most_bytes_;
    std::uint32_t most_layers_;
    PictureRecording made_for_{};
    VkExtent2D window_{0, 0};
    GpuImage pictures_;               // in GENERAL
    GpuBuffer readback_;              // one picture; made with the first read
    std::vector<std::uint64_t> held_; // by layer
    std::uint32_t next_ = 0;          // the layer written next
};
} // namespace kf

#endif // KF_RENDERER_VULKAN_PICTURE_RING_H
