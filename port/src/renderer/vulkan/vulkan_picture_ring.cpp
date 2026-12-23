#include "vulkan_picture_ring.h"

#include <algorithm>
#include <cstring>

namespace kf {
namespace {
std::uint64_t own_memory_bytes(VkPhysicalDevice gpu) {
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(gpu, &memory);
    std::uint64_t most = 0;
    for (std::uint32_t i = 0; i < memory.memoryHeapCount; ++i)
        if ((memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) != 0)
            most = std::max<std::uint64_t>(most, memory.memoryHeaps[i].size);
    return most;
}

GpuImage make_pictures(const VulkanDevice &device, const PictureRingSize &size) {
    ImageShape shape;
    shape.width = size.width;
    shape.height = size.height;
    shape.layers = size.pictures;
    // Sampled only as an image's view needs a use that takes one.
    shape.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    return GpuImage::create(device.device(), device.allocator(), shape);
}
} // namespace

PictureRing::PictureRing(const VulkanDevice &device) : device_(device) {
    VkPhysicalDeviceProperties gpu{};
    vkGetPhysicalDeviceProperties(device.physical(), &gpu);
    const bool own = gpu.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    most_bytes_ = picture_ring_budget(own_memory_bytes(device.physical()), own ? GpuKind::own_memory : GpuKind::shared_memory);
    most_layers_ = gpu.limits.maxImageArrayLayers;
}

PictureRingSize PictureRing::wanted_size(const PictureRecording &wanted, VkExtent2D window) const {
    return picture_ring_size(
        {wanted.seconds, wanted.pictures_per_second, window.width, window.height, most_bytes_, most_layers_});
}

bool PictureRing::fits(const PictureRecording &wanted, VkExtent2D window) const {
    return wanted.seconds == made_for_.seconds && window.width == window_.width && window.height == window_.height &&
           picture_ring_suits(made_for_.pictures_per_second, wanted.pictures_per_second);
}

bool PictureRing::fit(const PictureRecording &wanted, VkExtent2D window) {
    if (fits(wanted, window))
        return static_cast<bool>(pictures_);
    // Remembered even if there is no memory for it, so that is not tried at every picture.
    made_for_ = wanted;
    window_ = window;
    held_.clear();
    next_ = 0;
    readback_ = {};
    pictures_ = {}; // before the new one: there may not be room for both
    PictureRingSize size = wanted_size(wanted, window);
    if (size.pictures == 0)
        return false;
    GpuImage made = make_pictures(device_, size);
    if (const auto within = made ? pictures_within(size.pictures, made.allocated_bytes(), most_bytes_) : 0;
        within != 0 && within != size.pictures) {
        size.pictures = within;
        made = {};
        made = make_pictures(device_, size);
    }
    if (!made || !device_.run_now([&](VkCommandBuffer commands) {
            transition(commands, made.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        }))
        return false;
    pictures_ = std::move(made);
    return true;
}

void PictureRing::record(VkCommandBuffer commands, VkImage source, std::uint64_t number) {
    if (!pictures_)
        return;
    const ImageShape &shape = pictures_.shape();
    // The picture before is written: the two may be of one layer's memory next time round.
    transition(commands, pictures_.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
    VkImageBlit blit{};
    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[1] = {static_cast<int32_t>(window_.width), static_cast<int32_t>(window_.height), 1};
    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, next_, 1};
    blit.dstOffsets[1] = {static_cast<int32_t>(shape.width), static_cast<int32_t>(shape.height), 1};
    vkCmdBlitImage(commands, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, pictures_.image(), VK_IMAGE_LAYOUT_GENERAL, 1,
                   &blit, VK_FILTER_LINEAR);
    if (next_ < held_.size())
        held_[next_] = number;
    else
        held_.push_back(number);
    next_ = (next_ + 1) % shape.layers;
}

std::vector<std::uint64_t> PictureRing::numbers() const {
    std::vector<std::uint64_t> out = held_;
    if (pictures_ && out.size() == pictures_.shape().layers) // full: the next to go is the oldest
        std::ranges::rotate(out, out.begin() + next_);
    return out;
}

std::optional<Image> PictureRing::read(std::uint64_t number) {
    const auto at = std::ranges::find(held_, number);
    if (!pictures_ || at == held_.end())
        return std::nullopt;
    const ImageShape &shape = pictures_.shape();
    const std::size_t bytes = std::size_t{shape.width} * shape.height * 4;
    if (!readback_)
        readback_ = GpuBuffer::create(device_.allocator(), bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, BufferAccess::HostReads);
    if (!readback_ || !readback_.data())
        return std::nullopt;
    const bool copied = device_.run_now([&](VkCommandBuffer commands) {
        transition(commands, pictures_.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_GENERAL, VK_IMAGE_LAYOUT_GENERAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, static_cast<uint32_t>(at - held_.begin()), 1};
        copy.imageExtent = {shape.width, shape.height, 1};
        vkCmdCopyImageToBuffer(commands, pictures_.image(), VK_IMAGE_LAYOUT_GENERAL, readback_.buffer(), 1, &copy);
    });
    if (!copied)
        return std::nullopt;
    readback_.invalidate();
    Image out{shape.width, shape.height, std::vector<u8>(bytes)};
    std::memcpy(out.rgba.data(), readback_.data(), bytes);
    return out;
}
} // namespace kf
