#include "vulkan_pass_timer.h"

#include <span>
#include <utility>

namespace kf {
PassTimer::PassTimer(Key, const VulkanDevice &device, double ns_per_tick, std::uint64_t tick_mask)
    : device_(device.device()), ns_per_tick_(ns_per_tick), tick_mask_(tick_mask) {}

std::unique_ptr<PassTimer> PassTimer::create(const VulkanDevice &device, std::uint32_t frames_in_flight) {
    std::uint32_t count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(device.physical(), &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(device.physical(), &count, families.data());
    VkPhysicalDeviceProperties gpu{};
    vkGetPhysicalDeviceProperties(device.physical(), &gpu);
    const std::uint32_t bits = device.queue_family() < count ? families[device.queue_family()].timestampValidBits : 0;
    if (bits == 0 || !(gpu.limits.timestampPeriod > 0))
        return nullptr;
    const std::uint64_t mask = bits >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << bits) - 1;
    auto timer = std::make_unique<PassTimer>(Key{}, device, gpu.limits.timestampPeriod, mask);
    timer->slots_.resize(frames_in_flight);
    for (Slot &slot : timer->slots_) {
        VkQueryPoolCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
        info.queryType = VK_QUERY_TYPE_TIMESTAMP;
        info.queryCount = most_marks + 1; // and the start
        if (vkCreateQueryPool(device.device(), &info, nullptr, &slot.queries) != VK_SUCCESS)
            return nullptr;
    }
    return timer;
}

PassTimer::~PassTimer() {
    for (const Slot &slot : slots_)
        if (slot.queries)
            vkDestroyQueryPool(device_, slot.queries, nullptr);
}

void PassTimer::begin(VkCommandBuffer commands, std::uint32_t slot, std::uint64_t number) {
    current_ = &slots_[slot];
    current_->number = number;
    current_->marks.clear();
    marks_.clear();
    vkCmdResetQueryPool(commands, current_->queries, 0, most_marks + 1);
    vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, current_->queries, 0);
}

void PassTimer::mark(VkCommandBuffer commands, GpuPass pass) {
    if (!current_ || marks_.size() >= most_marks)
        return;
    marks_.push_back(pass);
    vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, current_->queries,
                        static_cast<std::uint32_t>(marks_.size()));
}

void PassTimer::submitted() {
    if (Slot *slot = std::exchange(current_, nullptr))
        slot->marks = marks_;
}

std::optional<PassTimes> PassTimer::take(std::uint32_t slot) {
    const std::vector<GpuPass> marks = std::exchange(slots_[slot].marks, {});
    if (marks.empty())
        return std::nullopt;
    std::array<std::uint64_t, most_marks + 1> ticks{};
    const auto count = static_cast<std::uint32_t>(marks.size() + 1);
    if (vkGetQueryPoolResults(device_, slots_[slot].queries, 0, count, count * sizeof ticks[0], ticks.data(),
                              sizeof ticks[0], VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
        return std::nullopt;
    PassTimes times;
    times.number = slots_[slot].number;
    for (std::size_t i = 0; i < marks.size(); ++i) {
        const std::uint64_t passed = (ticks[i + 1] - ticks[i]) & tick_mask_;
        times.ns[static_cast<std::size_t>(marks[i])] +=
            static_cast<std::uint64_t>(static_cast<double>(passed) * ns_per_tick_);
    }
    return times;
}
} // namespace kf
