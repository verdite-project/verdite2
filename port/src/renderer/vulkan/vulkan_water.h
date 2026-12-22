#ifndef KF_RENDERER_VULKAN_WATER_H
#define KF_RENDERER_VULKAN_WATER_H
// What the water's faces read when they are drawn (world.frag): the world as they mirror it, and
// the surfaces under them (vulkan_surfaces.h), whose depth says how much water is looked through.
//
// The mirror is a picture of its own: the world pass's faces drawn again, each corner taken to its
// image below the water (world.vert, draw_mirror), from the same eye. The image of a thing then
// stands at the very pixel of the water that shows it.
#include "vulkan_device.h"
#include "vulkan_render_pass.h"
#include "vulkan_resources.h"

#include <cstdint>
#include <memory>

namespace kf {
class WaterPictures {
    struct Key {
        explicit Key() = default;
    };

public:
    explicit WaterPictures(Key, VkDevice device) : device_(device) {}
    // Null on failure.
    static std::unique_ptr<WaterPictures> create(const VulkanDevice &device, VkFormat depth_format);
    ~WaterPictures();
    WaterPictures(const WaterPictures &) = delete;
    WaterPictures &operator=(const WaterPictures &) = delete;

    // Set 2 of the world pipelines: the mirror and the surfaces. Always one to bind: black, and no
    // surface, stand in for what is not there.
    VkDescriptorSetLayout set_layout() const { return set_layout_; }
    VkDescriptorSet pictures() const { return pictures_; }
    // For drawing the mirror itself: it cannot be read meanwhile.
    VkDescriptorSet nothing() const { return nothing_; }

    // The caller has waited for the frames that read the old ones. color: the world pipelines', which
    // draw in the mirror too. False on failure, with no mirror.
    [[nodiscard]] bool fit_mirror(uint32_t width, uint32_t height, VkFormat color);
    void drop_mirror();
    // The surfaces to read from now on; null for none.
    void read_surfaces(const GpuImage *surfaces);

    // The mirror's pass, cleared to the black that fog fades into; outside any other.
    void begin_mirror(VkCommandBuffer commands);
    void end_mirror(VkCommandBuffer commands);

private:
    [[nodiscard]] bool make_sets();
    [[nodiscard]] bool make_blank();
    void point(VkDescriptorSet set, uint32_t binding, VkSampler sampler, const GpuImage &image) const;
    VkSampler sampler_for(VkFormat color) const;

    VkDevice device_;
    const VulkanDevice *owner_ = nullptr;
    VkFormat depth_format_ = VK_FORMAT_UNDEFINED;
    VkSampler nearest_ = VK_NULL_HANDLE, linear_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkDescriptorSet pictures_ = VK_NULL_HANDLE, nothing_ = VK_NULL_HANDLE;
    GpuImage blank_;   // 1 x 1, all 0
    RenderPass pass_;
    GpuImage mirror_, depth_;
    Framebuffer framebuffer_;
};
} // namespace kf

#endif // KF_RENDERER_VULKAN_WATER_H
