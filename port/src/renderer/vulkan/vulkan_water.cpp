#include "vulkan_water.h"

#include "vulkan_pipelines.h"

#include <array>
#include <utility>

namespace kf {
namespace {
constexpr uint32_t binding_mirror = 0, binding_surfaces = 1;
constexpr VkFormat blank_format = VK_FORMAT_R32G32B32A32_SFLOAT;

VkDescriptorSetLayout create_set_layout(VkDevice device) {
    std::array<VkDescriptorSetLayoutBinding, 2> bindings{};
    for (uint32_t i = 0; i < bindings.size(); ++i) {
        bindings[i].binding = i;
        bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i].descriptorCount = 1;
        bindings[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    VkDescriptorSetLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    info.bindingCount = static_cast<uint32_t>(bindings.size());
    info.pBindings = bindings.data();
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    if (vkCreateDescriptorSetLayout(device, &info, nullptr, &layout) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    return layout;
}
} // namespace

std::unique_ptr<WaterPictures> WaterPictures::create(const VulkanDevice &device, VkFormat depth_format) {
    auto out = std::make_unique<WaterPictures>(Key{}, device.device());
    out->owner_ = &device;
    out->depth_format_ = depth_format;
    out->nearest_ = create_sampler(device.device(), VK_FILTER_NEAREST);
    out->linear_ = create_sampler(device.device(), VK_FILTER_LINEAR);
    out->set_layout_ = create_set_layout(device.device());
    if (!out->nearest_ || !out->linear_ || !out->set_layout_ || !out->make_sets() || !out->make_blank())
        return nullptr;
    for (VkDescriptorSet set : {out->pictures_, out->nothing_}) {
        out->point(set, binding_mirror, out->nearest_, out->blank_);
        out->point(set, binding_surfaces, out->nearest_, out->blank_);
    }
    return out;
}

WaterPictures::~WaterPictures() {
    if (pool_)
        vkDestroyDescriptorPool(device_, pool_, nullptr);
    if (set_layout_)
        vkDestroyDescriptorSetLayout(device_, set_layout_, nullptr);
    if (nearest_)
        vkDestroySampler(device_, nearest_, nullptr);
    if (linear_)
        vkDestroySampler(device_, linear_, nullptr);
}

bool WaterPictures::make_sets() {
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 4};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = 2;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    if (vkCreateDescriptorPool(device_, &pool, nullptr, &pool_) != VK_SUCCESS)
        return false;
    const std::array<VkDescriptorSetLayout, 2> layouts = {set_layout_, set_layout_};
    std::array<VkDescriptorSet, 2> sets{};
    VkDescriptorSetAllocateInfo allocate{};
    allocate.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocate.descriptorPool = pool_;
    allocate.descriptorSetCount = static_cast<uint32_t>(sets.size());
    allocate.pSetLayouts = layouts.data();
    if (vkAllocateDescriptorSets(device_, &allocate, sets.data()) != VK_SUCCESS)
        return false;
    pictures_ = sets[0];
    nothing_ = sets[1];
    return true;
}

bool WaterPictures::make_blank() {
    const ImageShape shape{1, 1, 1, blank_format, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                           VK_IMAGE_ASPECT_COLOR_BIT};
    blank_ = GpuImage::create(device_, owner_->allocator(), shape);
    if (!blank_)
        return false;
    return owner_->run_now([&](VkCommandBuffer commands) {
        transition(commands, blank_.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        const VkClearColorValue zero{};
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(commands, blank_.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
        transition(commands, blank_.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
}

void WaterPictures::point(VkDescriptorSet set, uint32_t binding, VkSampler sampler, const GpuImage &image) const {
    const VkDescriptorImageInfo info{sampler, image.view(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &info;
    vkUpdateDescriptorSets(device_, 1, &write, 0, nullptr);
}

VkSampler WaterPictures::sampler_for(VkFormat color) const {
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(owner_->physical(), color, &properties);
    const bool blends = properties.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    return blends ? linear_ : nearest_;
}

bool WaterPictures::fit_mirror(uint32_t width, uint32_t height, VkFormat color) {
    if (mirror_ && mirror_.shape().width == width && mirror_.shape().height == height && mirror_.shape().format == color)
        return true;
    drop_mirror();
    RenderPass pass = RenderPass::create(device_, {color, depth_format_, ColorLoad::Clear});
    GpuImage mirror = GpuImage::create(device_, owner_->allocator(),
                                       {width, height, 1, color,
                                        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                                        VK_IMAGE_ASPECT_COLOR_BIT});
    GpuImage depth = GpuImage::create(device_, owner_->allocator(),
                                      {width, height, 1, depth_format_, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,
                                       VK_IMAGE_ASPECT_DEPTH_BIT});
    if (!pass || !mirror || !depth)
        return false;
    const std::array<VkImageView, 2> views = {mirror.view(), depth.view()};
    Framebuffer framebuffer = Framebuffer::create(device_, pass, views, {width, height});
    if (!framebuffer)
        return false;
    // Bound in every picture, and first drawn when there is water in one.
    const bool readied = owner_->run_now([&](VkCommandBuffer commands) {
        transition(commands, mirror.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
    if (!readied)
        return false;
    pass_ = std::move(pass);
    framebuffer_ = std::move(framebuffer);
    mirror_ = std::move(mirror);
    depth_ = std::move(depth);
    point(pictures_, binding_mirror, sampler_for(color), mirror_);
    return true;
}

void WaterPictures::drop_mirror() {
    point(pictures_, binding_mirror, nearest_, blank_);
    framebuffer_ = {};
    mirror_ = {};
    depth_ = {};
    pass_ = {};
}

void WaterPictures::read_surfaces(const GpuImage *surfaces) {
    point(pictures_, binding_surfaces, nearest_, surfaces && *surfaces ? *surfaces : blank_);
}

void WaterPictures::begin_mirror(VkCommandBuffer commands) {
    transition(commands, mirror_.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
               VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    transition(commands, depth_.image(), VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
               VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    begin_pass(commands, pass_, framebuffer_);
}

void WaterPictures::end_mirror(VkCommandBuffer commands) {
    vkCmdEndRenderPass(commands);
    transition(commands, mirror_.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}
} // namespace kf
