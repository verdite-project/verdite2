// The Vulkan backend: draws an update's faces into a target of the logical
// size times the scale, then scales that into the window's swapchain image.
// Without a window it draws the target only (tests, headless captures).
#include <kf/renderer/backend.h>
#include <kf/renderer/picture_rect.h>

#include "vulkan_ambient_occlusion.h"
#include "vulkan_device.h"
#include "vulkan_downsample.h"
#include "vulkan_pass_timer.h"
#include "vulkan_picture_ring.h"
#include "vulkan_pipelines.h"
#include "vulkan_render_pass.h"
#include "vulkan_resources.h"
#include "vulkan_screen_pass.h"
#include "vulkan_surfaces.h"
#include "vulkan_swapchain.h"
#include "vulkan_ui.h"
#include "vulkan_wait.h"
#include "vulkan_water.h"
#include "../texture_mips.h"

#include <SDL3/SDL_video.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

namespace kf {
namespace {
constexpr int frames_in_flight = 2;
static_assert(ScreenPass::frames_in_flight == frames_in_flight);
// 256 x 256 down to 1 x 1.
constexpr uint32_t page_mip_levels = 9;
constexpr VkDeviceSize motion_bytes = sizeof(Motion);
constexpr VkDeviceSize light_set_bytes = sizeof(LightSetRows);
// The target is cleared and drawn at the original 15-bit precision when it can be.
constexpr VkFormat classic_format = VK_FORMAT_A1R5G5B5_UNORM_PACK16;
constexpr VkFormat true_color_format = VK_FORMAT_R8G8B8A8_UNORM;

// The fixed equations each blend mode is drawn with, in order.
struct BlendPass {
    BlendEquation equation;
    uint32_t flags;
};
std::vector<BlendPass> blend_passes(BlendMode mode) {
    switch (mode) {
    case BlendMode::opaque: return {{BlendEquation::None, 0}};
    case BlendMode::average: return {{BlendEquation::Average, 0}};
    case BlendMode::add:
    case BlendMode::add_quarter: return {{BlendEquation::AddWeighted, 0}};
    case BlendMode::subtract:
        return {{BlendEquation::AddWeighted, 0}, {BlendEquation::ReverseSubtract, draw_subtract_stp_pass}};
    }
    return {};
}

// How far a look through murky water goes to be 63% of the way to its colour, in world units: main's.
constexpr float murk_distance = 1886;

// The PS1 cleared in 15-bit colour.
float clear_channel(u8 value) { return static_cast<float>(value >> color5_color8_shift) / color5_max; }

u8 expand5(uint32_t channel) {
    return static_cast<u8>((channel << color5_color8_shift) | (channel >> color5_replication_shift));
}

// The window keeps a size for this many pictures before the recorder's ring is made for it: dragged,
// it has a new one at every picture.
constexpr int steady_window_presents = 30;

struct FrameSlot {
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkFence done = VK_NULL_HANDLE;
    VkSemaphore acquired = VK_NULL_HANDLE;
    VkDescriptorSet descriptors = VK_NULL_HANDLE;
    GpuBuffer motions;
    GpuBuffer light_sets;
    GpuBuffer point_lights;
};

LightSetRows light_set_rows(const ShownLightSet &set) {
    LightSetRows out{};
    const std::array<float, 3> fog = {static_cast<float>(set.fog.curve), set.fog.slope, 0};
    for (std::size_t r = 0; r < 3; ++r) {
        out.rows[r] = {set.dots_from_model[r * 3], set.dots_from_model[r * 3 + 1], set.dots_from_model[r * 3 + 2],
                       fog[r]};
        out.rows[r + 3] = {set.color_matrix[r * 3], set.color_matrix[r * 3 + 1], set.color_matrix[r * 3 + 2],
                           set.ambient[r]};
        out.rows[r + 6] = {set.normal_to_camera[r * 3], set.normal_to_camera[r * 3 + 1],
                           set.normal_to_camera[r * 3 + 2], 0};
        out.rows[r + 9] = {static_cast<float>(set.around[r * 3]), static_cast<float>(set.around[r * 3 + 1]),
                           static_cast<float>(set.around[r * 3 + 2]), r == 0 && set.around[4] != 0 ? 1.0f : 0.0f};
    }
    return out;
}

// The frame's ShownPointLights as world.frag reads them.
struct PointLightRows {
    std::array<uint32_t, 4> count;       // in the first
    struct Light {
        std::array<float, 4> place;      // and the radius
        std::array<float, 4> color;
    };
    std::array<Light, most_point_lights> lights;
};
static_assert(sizeof(PointLightRows) == 16 + 32 * most_point_lights);

class VulkanBackend final : public RenderBackend {
public:
    VulkanBackend(std::unique_ptr<VulkanDevice> device, SDL_Window *window);
    ~VulkanBackend() override;
    VulkanBackend(const VulkanBackend &) = delete;
    VulkanBackend &operator=(const VulkanBackend &) = delete;
    [[nodiscard]] bool start(std::string &error);

    const char *name() const override { return "Vulkan"; }
    std::string gpu() const override { return device_->description(); }
    PictureOptions drawable(const PictureOptions &wanted) const override {
        PictureOptions out = wanted;
        out.anisotropy = std::clamp(wanted.anisotropy, 1, static_cast<int>(device_->max_anisotropy()));
        return out;
    }
    void set_wait_tick(WaitTick tick) override { wait_tick_ = tick; }
    bool set_target(int logical_width, int scale) override;
    void set_options(const PictureOptions &options) override;
    void upload_layer(u8 layer, const Image &texels) override;
    void upload_frame(std::span<const GpuVertex> vertices, std::span<const DrawRun> runs, const FrameStyle &style,
                      const DepthCue &cue) override;
    void present(const FrameView &view, int window_width, int window_height, const verdite::ui::Frame *ui) override;
    void copy_next_present() override { window_copy_ = WindowCopy::Wanted; }
    std::optional<Image> take_window_copy() override;
    void note_next_present(const PresentNote &note) override { note_ = note; }
    std::vector<PassTimes> take_pass_times() override { return std::exchange(pass_times_, {}); }
    std::uint64_t take_waited_ns() override { return std::exchange(waited_ns_, 0); }
    void record_pictures(const PictureRecording &wanted) override { recording_ = wanted; }
    std::vector<std::uint64_t> hold_recorded() override;
    std::optional<Image> read_recorded(std::uint64_t number) override { return ring_ ? ring_->read(number) : std::nullopt; }
    void resume_recording() override { recorder_held_ = false; }
    void draw(const FrameView &view) override;
    std::optional<Image> capture() override;
    bool keep(u8 slot) override;

private:
    VkFormat wanted_color_format() const;
    bool make_target();
    bool make_pages();
    bool make_smooth_sampler();
    void bind_pages(const FrameSlot &slot);
    bool make_frame_slots();
    void fit_downsample();
    void fit_surfaces();
    void fit_occlusion();
    void fit_water();
    bool flush_layers();
    bool wait_for_frames();
    bool write_storage(VkDescriptorSet descriptors, uint32_t binding, GpuBuffer &buffer,
                       std::span<const std::byte> contents, VkDeviceSize least_bytes);
    bool write_motions(FrameSlot &slot, std::span<const Motion> motions);
    bool write_light_sets(FrameSlot &slot, std::span<const ShownLightSet> sets);
    bool write_point_lights(FrameSlot &slot, std::span<const ShownPointLight> lights);
    FrameSlot *begin_frame(const FrameView &view);
    bool end_frame(FrameSlot &slot, const SwapchainImage *image);
    void draw_kept(VkCommandBuffer commands, const GpuImage &kept);
    uint32_t fog_flags() const;
    DrawConstants draw_constants(const FrameView &view) const;
    void measure_surfaces(VkCommandBuffer commands, const DrawConstants &constants, const FrameSlot &slot);
    void draw_mirrored(VkCommandBuffer commands, DrawConstants constants, const FrameSlot &slot);
    void draw_world(VkCommandBuffer commands, const FrameView &view, const FrameSlot &slot);
    void draw_runs(VkCommandBuffer commands, DrawConstants constants, const FrameSlot &slot);
    void draw_run(VkCommandBuffer commands, DrawConstants constants, const DrawRun &run, DrawState state);
    void bind_world(VkCommandBuffer commands, const FrameSlot &slot, VkDescriptorSet water);
    VkExtent2D shown_size() const;
    PictureRect window_rect(VkExtent2D extent) const;
    const GpuImage &shown_picture(VkCommandBuffer commands, VkImageLayout layout);
    void show_picture(VkCommandBuffer commands, const SwapchainImage &image);
    void blit_to(VkCommandBuffer commands, const GpuImage &source, VkImage image, VkExtent2D extent);
    void prepare_ui(VkCommandBuffer commands, const verdite::ui::Frame *ui);
    void draw_interface(VkCommandBuffer commands, const SwapchainImage &image, const verdite::ui::Frame *ui);

    void copy_window(VkCommandBuffer commands, const SwapchainImage &image);
    void time_passes(VkCommandBuffer commands, const PresentNote &note);
    void mark(VkCommandBuffer commands, GpuPass pass) {
        if (timer_)
            timer_->mark(commands, pass);
    }
    bool ready_recorder();
    void record_window(VkCommandBuffer commands, const SwapchainImage &image, std::uint64_t number);
    // Runs wait, a wait for the GPU or the display, and counts how long it took.
    template <typename Wait> auto waited(Wait wait) {
        const auto start = std::chrono::steady_clock::now();
        auto result = wait();
        waited_ns_ += static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count());
        return result;
    }

    std::unique_ptr<VulkanDevice> device_;
    SDL_Window *window_;
    WaitTick wait_tick_ = nullptr;
    std::unique_ptr<VulkanSwapchain> swapchain_;
    PictureOptions options_;
    int logical_width_ = render_width, scale_ = 1;
    VkFormat depth_format_ = VK_FORMAT_UNDEFINED;
    std::unique_ptr<WorldPipelines> pipelines_;
    std::unique_ptr<Downsample> downsample_;   // window only
    bool downsampled_ = false;                 // the window shows downsample_'s picture
    std::unique_ptr<ScreenPass> screen_;       // window only
    std::unique_ptr<SurfaceBuffer> surfaces_;
    std::unique_ptr<AmbientOcclusion> occlusion_;
    std::unique_ptr<WaterPictures> water_;
    bool surfaces_ready_ = false;              // surfaces_ is wanted, and fits the target
    bool occlusion_ready_ = false;             // so does occlusion_
    bool mirror_ready_ = false;                // so does water_'s mirror
    GpuImage target_, depth_;
    Framebuffer world_framebuffer_;   // target_ and depth_ in pipelines_'s pass
    VkImageLayout target_layout_ = VK_IMAGE_LAYOUT_UNDEFINED;
    std::array<GpuImage, kept_picture_count> kept_;   // in TRANSFER_SRC_OPTIMAL
    GpuImage pages_;
    VkSampler nearest_ = VK_NULL_HANDLE;
    VkSampler smooth_ = VK_NULL_HANDLE;   // trilinear, for mipmapped bilinear filtering
    struct PendingLayer {
        u8 layer;
        std::vector<Image> levels;   // texture_mip_chain
    };
    std::vector<PendingLayer> pending_layers_;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
    std::array<FrameSlot, frames_in_flight> slots_;
    std::uint64_t frame_number_ = 0;
    GpuBuffer vertices_;
    std::vector<DrawRun> runs_;
    FrameStyle style_;
    DepthCue cue_;
    bool frame_drawn_ = false;
    std::unique_ptr<UiPass> ui_;   // made with the first frame of the interface to a window
    bool ui_failed_ = false;
    enum class WindowCopy : std::uint8_t { None, Wanted, Made };
    WindowCopy window_copy_ = WindowCopy::None;
    GpuBuffer window_texels_;   // of the presented image, window_extent_ of them
    VkExtent2D window_extent_{0, 0};
    std::optional<PresentNote> note_;          // the next present's
    std::unique_ptr<PassTimer> timer_;         // made with the first timed present
    bool timer_failed_ = false;
    std::vector<PassTimes> pass_times_;        // for take_pass_times
    std::uint64_t waited_ns_ = 0;
    PictureRecording recording_;
    std::unique_ptr<PictureRing> ring_;        // made with the first picture recorded
    bool recorder_held_ = false;
    VkExtent2D steady_window_{0, 0};           // the window's size at the last present,
    int steady_presents_ = 0;                  // and for how many it has been that
};

bool format_supports(VkPhysicalDevice physical, VkFormat format, VkFormatFeatureFlags features) {
    VkFormatProperties properties{};
    vkGetPhysicalDeviceFormatProperties(physical, format, &properties);
    return (properties.optimalTilingFeatures & features) == features;
}

struct DepthCandidate {
    VkFormat format;
    const char *name;
};
// Depth-only formats, best first. No stencil formats: the layout transitions
// use the depth aspect alone, which is invalid for depth/stencil formats.
constexpr std::array<DepthCandidate, 3> depth_candidates = {{
    {VK_FORMAT_D32_SFLOAT, "D32_SFLOAT"},
    {VK_FORMAT_X8_D24_UNORM_PACK32, "X8_D24_UNORM"},
    {VK_FORMAT_D16_UNORM, "D16_UNORM"},
}};

// The first candidate the device can attach as a depth buffer, or null.
const DepthCandidate *pick_depth_format(VkPhysicalDevice physical) {
    const VkFormatFeatureFlags depth_features = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT;
    for (const DepthCandidate &candidate : depth_candidates) {
        if (format_supports(physical, candidate.format, depth_features))
            return &candidate;
    }
    return nullptr;
}

VulkanBackend::VulkanBackend(std::unique_ptr<VulkanDevice> device, SDL_Window *window)
    : device_(std::move(device)), window_(window) {}

VulkanBackend::~VulkanBackend() {
    VkDevice device = device_->device();
    vkDeviceWaitIdle(device);
    for (FrameSlot &slot : slots_) {
        if (slot.done)
            vkDestroyFence(device, slot.done, nullptr);
        if (slot.acquired)
            vkDestroySemaphore(device, slot.acquired, nullptr);
    }
    pipelines_.reset();
    occlusion_.reset();
    water_.reset();
    surfaces_.reset();
    screen_.reset();
    if (descriptor_pool_)
        vkDestroyDescriptorPool(device, descriptor_pool_, nullptr);
    if (set_layout_)
        vkDestroyDescriptorSetLayout(device, set_layout_, nullptr);
    if (nearest_)
        vkDestroySampler(device, nearest_, nullptr);
    if (smooth_)
        vkDestroySampler(device, smooth_, nullptr);
}

bool VulkanBackend::start(std::string &error) {
    const DepthCandidate *depth = pick_depth_format(device_->physical());
    if (!depth) {
        error = "depth format";
        return false;
    }
    depth_format_ = depth->format;
    std::printf("[vulkan] depth %s\n", depth->name);
    if (window_) {
        swapchain_ = std::make_unique<VulkanSwapchain>(*device_, window_, device_->take_surface());
        downsample_ = Downsample::create(*device_);
        if (!downsample_) {
            error = "supersampling pipeline";
            return false;
        }
        screen_ = ScreenPass::create(*device_);
        if (!screen_) {
            error = "screen shader pipeline";
            return false;
        }
    }
    if (!make_pages() || !make_frame_slots()) {
        error = "texture or frame resources";
        return false;
    }
    surfaces_ = SurfaceBuffer::create(*device_, set_layout_, depth_format_);
    occlusion_ = AmbientOcclusion::create(*device_);
    if (!surfaces_ || !occlusion_) {
        error = "ambient occlusion pipelines";
        return false;
    }
    water_ = WaterPictures::create(*device_, depth_format_);
    if (!water_) {
        error = "water pictures";
        return false;
    }
    if (!make_target()) {
        error = "render target";
        return false;
    }
    std::printf("[vulkan] %s, target %s\n", device_->name().c_str(),
                wanted_color_format() == classic_format ? "15-bit" : "24-bit");
    return true;
}

VkFormat VulkanBackend::wanted_color_format() const {
    const VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_BLIT_SRC_BIT |
                                        VK_FORMAT_FEATURE_BLIT_DST_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if (!options_.true_color && format_supports(device_->physical(), classic_format, needed))
        return classic_format;
    return true_color_format;
}

// The target and depth buffer for the current size and colour precision,
// cleared to black, and the pipelines for their formats.
bool VulkanBackend::make_target() {
    if (!wait_for_frames())
        return false;
    const VkFormat format = wanted_color_format();
    ImageShape color{static_cast<uint32_t>(logical_width_ * scale_), static_cast<uint32_t>(render_height * scale_), 1,
                     format,
                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                         VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                     VK_IMAGE_ASPECT_COLOR_BIT};
    ImageShape depth = color;
    depth.format = depth_format_;
    depth.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    depth.aspect = VK_IMAGE_ASPECT_DEPTH_BIT;
    GpuImage new_target = GpuImage::create(device_->device(), device_->allocator(), color);
    GpuImage new_depth = GpuImage::create(device_->device(), device_->allocator(), depth);
    if (!new_target || !new_depth)
        return false;
    if (!pipelines_ || pipelines_->color_format() != format) {
        const std::array<VkDescriptorSetLayout, 3> sets = {set_layout_, occlusion_->set_layout(), water_->set_layout()};
        auto made = WorldPipelines::create(*device_, sets, format, depth_format_);
        if (!made)
            return false;
        pipelines_ = std::move(made);
    }
    const std::array<VkImageView, 2> views = {new_target.view(), new_depth.view()};
    Framebuffer new_framebuffer =
        Framebuffer::create(device_->device(), pipelines_->render_pass(), views, {color.width, color.height});
    if (!new_framebuffer)
        return false;
    const bool cleared = device_->run_now([&](VkCommandBuffer commands) {
        transition(commands, new_target.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        const VkClearColorValue black{};
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(commands, new_target.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
        transition(commands, new_target.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    });
    if (!cleared)
        return false;
    world_framebuffer_ = std::move(new_framebuffer);
    target_ = std::move(new_target);
    depth_ = std::move(new_depth);
    target_layout_ = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    frame_drawn_ = false;
    fit_downsample();
    fit_surfaces();
    return true;
}

// Supersampling shows the target averaged down by its factor, when the target
// is a whole multiple of it; otherwise the window gets the target as it is.
// The frames in flight are done with the old picture.
void VulkanBackend::fit_downsample() {
    const auto factor = static_cast<uint32_t>(std::max(options_.supersample, 1));
    downsampled_ = downsample_ && target_ && factor > 1 && downsample_->fit(target_, factor);
}

// The target's pixels, or the averaged picture's when supersampling.
VkExtent2D VulkanBackend::shown_size() const {
    const uint32_t factor = downsampled_ ? static_cast<uint32_t>(options_.supersample) : 1;
    return {target_.shape().width / factor, target_.shape().height / factor};
}

// The surfaces are measured once per shown pixel, for the occlusion and the murk. The frames in
// flight are done with the old buffers.
void VulkanBackend::fit_surfaces() {
    surfaces_ready_ = false;
    if ((options_.ambient_occlusion > 0.0f || options_.murk) && target_) {
        const VkExtent2D size = shown_size();
        surfaces_ready_ = surfaces_->fit(size.width, size.height);
        if (!surfaces_ready_)
            std::fprintf(stderr, "[vulkan] cannot make the surface buffer\n");
    }
    fit_occlusion();
    fit_water();
}

void VulkanBackend::fit_water() {
    water_->read_surfaces(surfaces_ready_ ? &surfaces_->surfaces() : nullptr);
    mirror_ready_ = false;
    if (!options_.reflections || !target_) {
        water_->drop_mirror();
        return;
    }
    const VkExtent2D size = shown_size();
    mirror_ready_ = water_->fit_mirror(size.width, size.height, target_.shape().format);
    if (!mirror_ready_)
        std::fprintf(stderr, "[vulkan] cannot make the water's mirror\n");
}

void VulkanBackend::fit_occlusion() {
    occlusion_ready_ = false;
    if (options_.ambient_occlusion <= 0.0f || !surfaces_ready_)
        return;
    occlusion_ready_ = occlusion_->fit(surfaces_->surfaces(), logical_width_, scale_, options_.occlusion_quality);
    if (!occlusion_ready_)
        std::fprintf(stderr, "[vulkan] cannot make the ambient occlusion buffers\n");
}

// One RGBA8 layer per texture page and palette, with its mip chain (texture_mips.h):
// sampled as the PS1 did through nearest_, filtered through smooth_.
bool VulkanBackend::make_pages() {
    ImageShape shape{texture_page_extent,
                     texture_page_extent,
                     texture_layer_capacity,
                     VK_FORMAT_R8G8B8A8_UNORM,
                     VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                     VK_IMAGE_ASPECT_COLOR_BIT,
                     page_mip_levels};
    pages_ = GpuImage::create(device_->device(), device_->allocator(), shape);
    if (!pages_)
        return false;
    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = VK_FILTER_NEAREST;
    sampler.minFilter = VK_FILTER_NEAREST;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vkCreateSampler(device_->device(), &sampler, nullptr, &nearest_) != VK_SUCCESS || !make_smooth_sampler())
        return false;
    return device_->run_now([&](VkCommandBuffer commands) {
        transition(commands, pages_.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
}

// The trilinear sampler at the anisotropy wanted (options_), replacing the old
// one, which the frames in flight are done with. On failure the old one stays.
bool VulkanBackend::make_smooth_sampler() {
    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = VK_FILTER_LINEAR;
    sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampler.maxLod = VK_LOD_CLAMP_NONE;
    sampler.anisotropyEnable = options_.anisotropy > 1 ? VK_TRUE : VK_FALSE;
    sampler.maxAnisotropy = static_cast<float>(options_.anisotropy);
    VkSampler made = VK_NULL_HANDLE;
    if (vkCreateSampler(device_->device(), &sampler, nullptr, &made) != VK_SUCCESS)
        return false;
    if (smooth_)
        vkDestroySampler(device_->device(), smooth_, nullptr);
    smooth_ = made;
    return true;
}

// The pages through both samplers, into a slot's set.
void VulkanBackend::bind_pages(const FrameSlot &slot) {
    const std::array<VkDescriptorImageInfo, 2> images = {{
        {nearest_, pages_.view(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {smooth_, pages_.view(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
    }};
    std::array<VkWriteDescriptorSet, 2> writes{};
    for (std::size_t i = 0; i < writes.size(); ++i) {
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[i].dstSet = slot.descriptors;
        writes[i].dstBinding = i == 0 ? world_binding_pages : world_binding_smooth_pages;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[i].pImageInfo = &images[i];
    }
    vkUpdateDescriptorSets(device_->device(), static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);
}

bool VulkanBackend::make_frame_slots() {
    const std::array<VkDescriptorPoolSize, 2> sizes = {{
        {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2 * frames_in_flight},
        {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3 * frames_in_flight},
    }};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.maxSets = frames_in_flight;
    pool.poolSizeCount = static_cast<uint32_t>(sizes.size());
    pool.pPoolSizes = sizes.data();
    VkDevice device = device_->device();
    if (vkCreateDescriptorPool(device, &pool, nullptr, &descriptor_pool_) != VK_SUCCESS)
        return false;
    set_layout_ = create_world_set_layout(device);
    if (!set_layout_)
        return false;
    for (FrameSlot &slot : slots_) {
        VkCommandBufferAllocateInfo allocate{};
        allocate.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        allocate.commandPool = device_->command_pool();
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 1;
        VkFenceCreateInfo fence{};
        fence.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        fence.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        VkSemaphoreCreateInfo semaphore{};
        semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        VkDescriptorSetAllocateInfo set{};
        set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        set.descriptorPool = descriptor_pool_;
        set.descriptorSetCount = 1;
        set.pSetLayouts = &set_layout_;
        if (vkAllocateCommandBuffers(device, &allocate, &slot.commands) != VK_SUCCESS ||
            vkCreateFence(device, &fence, nullptr, &slot.done) != VK_SUCCESS ||
            vkCreateSemaphore(device, &semaphore, nullptr, &slot.acquired) != VK_SUCCESS ||
            vkAllocateDescriptorSets(device, &set, &slot.descriptors) != VK_SUCCESS)
            return false;
        bind_pages(slot);
        if (!write_motions(slot, {}) || !write_light_sets(slot, {}) || !write_point_lights(slot, {}))
            return false;
    }
    return true;
}

bool VulkanBackend::wait_for_frames() {
    std::array<VkFence, frames_in_flight> fences{};
    for (std::size_t i = 0; i < slots_.size(); ++i)
        fences[i] = slots_[i].done;
    if (!fences[0])
        return true;
    return waited([&] { return wait_for_fences(device_->device(), fences, wait_tick_); });
}

bool VulkanBackend::set_target(int logical_width, int scale) {
    if (logical_width == logical_width_ && scale == scale_ && target_)
        return true;
    const int old_width = logical_width_, old_scale = scale_;
    logical_width_ = logical_width;
    scale_ = scale;
    if (make_target())
        return true;
    logical_width_ = old_width;
    scale_ = old_scale;
    return false;
}

void VulkanBackend::set_options(const PictureOptions &options) {
    const bool precision_changed = options.true_color != options_.true_color;
    const bool supersample_changed = options.supersample != options_.supersample;
    const bool occlusion_changed = (options.ambient_occlusion > 0.0f) != (options_.ambient_occlusion > 0.0f) ||
                                   options.occlusion_quality != options_.occlusion_quality;
    const bool water_changed = options.reflections != options_.reflections || options.murk != options_.murk;
    const int old_anisotropy = options_.anisotropy;
    options_ = options;
    if (options.anisotropy != old_anisotropy && smooth_ && wait_for_frames()) {
        if (!make_smooth_sampler()) {
            std::fprintf(stderr, "[vulkan] cannot make the anisotropic sampler\n");
            options_.anisotropy = old_anisotropy;
        }
        for (const FrameSlot &slot : slots_)
            bind_pages(slot);
    }
    if (precision_changed && target_) {
        if (!make_target())
            std::fprintf(stderr, "[vulkan] cannot remake the render target\n");
        return;
    }
    if ((supersample_changed || occlusion_changed || water_changed) && wait_for_frames()) {
        fit_downsample();
        fit_surfaces();
    }
}

void VulkanBackend::upload_layer(u8 layer, const Image &texels) {
    std::vector<Image> levels = texture_mip_chain(texels);
    if (levels.size() != page_mip_levels)
        return;
    pending_layers_.push_back({layer, std::move(levels)});
}

// Copies the layers uploaded since the last present, every mip level, into the texture array.
bool VulkanBackend::flush_layers() {
    if (pending_layers_.empty())
        return true;
    VkDeviceSize bytes = 0;
    for (const PendingLayer &pending : pending_layers_)
        for (const Image &level : pending.levels)
            bytes += level.rgba.size();
    GpuBuffer staging = GpuBuffer::create(device_->allocator(), bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                          BufferAccess::HostWrites);
    if (!staging || !staging.data())
        return false;
    std::vector<VkBufferImageCopy> copies;
    VkDeviceSize offset = 0;
    for (const PendingLayer &pending : pending_layers_) {
        for (uint32_t level = 0; level < pending.levels.size(); ++level) {
            const Image &texels = pending.levels[level];
            std::memcpy(static_cast<u8 *>(staging.data()) + offset, texels.rgba.data(), texels.rgba.size());
            VkBufferImageCopy copy{};
            copy.bufferOffset = offset;
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, pending.layer, 1};
            copy.imageExtent = {texels.width, texels.height, 1};
            copies.push_back(copy);
            offset += texels.rgba.size();
        }
    }
    staging.flush();
    pending_layers_.clear();
    return device_->run_now([&](VkCommandBuffer commands) {
        transition(commands, pages_.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        vkCmdCopyBufferToImage(commands, staging.buffer(), pages_.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               static_cast<uint32_t>(copies.size()), copies.data());
        transition(commands, pages_.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    });
}

void VulkanBackend::upload_frame(std::span<const GpuVertex> vertices, std::span<const DrawRun> runs,
                                 const FrameStyle &style, const DepthCue &cue) {
    if (!wait_for_frames())
        return;
    const VkDeviceSize bytes = std::max<VkDeviceSize>(vertices.size_bytes(), sizeof(GpuVertex));
    if (!vertices_ || vertices_.size() < bytes) {
        vertices_ = GpuBuffer::create(device_->allocator(), bytes * 2, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                      BufferAccess::HostWrites);
        if (!vertices_ || !vertices_.data()) {
            runs_.clear();
            return;
        }
    }
    if (!vertices.empty())
        std::memcpy(vertices_.data(), vertices.data(), vertices.size_bytes());
    vertices_.flush();
    runs_.assign(runs.begin(), runs.end());
    style_ = style;
    cue_ = cue;
    frame_drawn_ = false;
}

// Grows buffer to hold contents (at least least_bytes), pointing binding at it
// when it is remade, and copies contents in.
bool VulkanBackend::write_storage(VkDescriptorSet descriptors, uint32_t binding, GpuBuffer &buffer,
                                  std::span<const std::byte> contents, VkDeviceSize least_bytes) {
    const VkDeviceSize bytes = std::max<VkDeviceSize>(contents.size_bytes(), least_bytes);
    if (!buffer || buffer.size() < bytes) {
        buffer = GpuBuffer::create(device_->allocator(), bytes * 2, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                   BufferAccess::HostWrites);
        if (!buffer || !buffer.data())
            return false;
        VkDescriptorBufferInfo info{buffer.buffer(), 0, VK_WHOLE_SIZE};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = descriptors;
        write.dstBinding = binding;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.pBufferInfo = &info;
        vkUpdateDescriptorSets(device_->device(), 1, &write, 0, nullptr);
    }
    if (!contents.empty())
        std::memcpy(buffer.data(), contents.data(), contents.size_bytes());
    buffer.flush();
    return true;
}

bool VulkanBackend::write_motions(FrameSlot &slot, std::span<const Motion> motions) {
    return write_storage(slot.descriptors, world_binding_motions, slot.motions, std::as_bytes(motions), motion_bytes);
}

bool VulkanBackend::write_light_sets(FrameSlot &slot, std::span<const ShownLightSet> sets) {
    std::vector<LightSetRows> rows;
    rows.reserve(sets.size());
    for (const ShownLightSet &set : sets)
        rows.push_back(light_set_rows(set));
    return write_storage(slot.descriptors, world_binding_light_sets, slot.light_sets,
                         std::as_bytes(std::span<const LightSetRows>{rows}), light_set_bytes);
}

bool VulkanBackend::write_point_lights(FrameSlot &slot, std::span<const ShownPointLight> lights) {
    PointLightRows rows{};
    const std::size_t count = std::min(lights.size(), rows.lights.size());
    rows.count[0] = static_cast<uint32_t>(count);
    for (std::size_t i = 0; i < count; ++i) {
        const ShownPointLight &light = lights[i];
        rows.lights[i] = {{light.place[0], light.place[1], light.place[2], light.radius},
                          {light.color[0], light.color[1], light.color[2], 0}};
    }
    return write_storage(slot.descriptors, world_binding_point_lights, slot.point_lights,
                         std::as_bytes(std::span(&rows, 1)), sizeof rows);
}

// Fog drawn per pixel, for a world update; a 2D one keeps its corners' colours.
uint32_t VulkanBackend::fog_flags() const {
    if (!cue_.world)
        return 0;
    switch (options_.fog) {
    case FogMode::Depth:
        return draw_fog_depth;
    case FogMode::Distance:
        return draw_fog_distance;
    case FogMode::Corners:
        return 0;
    }
    return 0;
}

DrawConstants VulkanBackend::draw_constants(const FrameView &view) const {
    DrawConstants constants{};
    const int extra_columns = (logical_width_ - render_width) / 2;
    constants.view_columns = {static_cast<float>(extra_columns), static_cast<float>(logical_width_) / 2.0f};
    constants.center = {view.center_x, view.center_y};
    constants.projection_distance = view.projection_distance;
    constants.flags = (view.reproject ? draw_reproject : 0) | (view.whole_pixels ? draw_whole_pixels : 0) |
                      (options_.true_color ? draw_true_color : 0) |
                      (options_.texture_filter == TextureFilter::Bilinear ? draw_filter_bilinear : 0) |
                      (options_.texture_filter == TextureFilter::ThreePoint ? draw_filter_three_point : 0) |
                      (options_.texture_filter == TextureFilter::Sharp ? draw_filter_sharp : 0) |
                      (occlusion_ready_ ? draw_occlusion : 0) | fog_flags() |
                      (options_.mipmaps ? draw_mipmaps : 0) | (options_.pixel_lighting ? draw_pixel_lighting : 0) |
                      (options_.waves ? draw_ripples : 0);
    constants.pixel_scale = static_cast<uint32_t>(scale_);
    constants.carry = view.carry;
    constants.cue_projection_distance = cue_.projection_distance;
    constants.anisotropy = static_cast<float>(options_.anisotropy);
    constants.enhanced_depth = options_.enhanced_depth;
    const auto to_world = [&](std::size_t row) {
        return std::array{view.camera_to_world[row * 3], view.camera_to_world[row * 3 + 1],
                          view.camera_to_world[row * 3 + 2], view.camera_world[row]};
    };
    constants.world_x = to_world(0);
    constants.world_z = to_world(2);
    constants.world_y = to_world(1);
    constants.water_seconds = view.water_seconds;
    constants.murk_distance = options_.murk && surfaces_ready_ ? murk_distance : 0.0f;
    // Seen from under it, water does not mirror; the world's y is down.
    if (mirror_ready_ && view.mirror_height && view.camera_world[1] < *view.mirror_height) {
        constants.mirror_height = *view.mirror_height;
        constants.flags |= draw_reflections;
    }
    return constants;
}

// The surfaces as this frame shows them, and the occlusion measured over them.
void VulkanBackend::measure_surfaces(VkCommandBuffer commands, const DrawConstants &constants, const FrameSlot &slot) {
    const SurfaceFrame frame{vertices_ ? vertices_.buffer() : VK_NULL_HANDLE, runs_, slot.descriptors, constants};
    surfaces_->record(commands, frame);
    mark(commands, GpuPass::surfaces);
    if (!occlusion_ready_)
        return;
    occlusion_->record(commands, constants, options_.ambient_occlusion);
    mark(commands, GpuPass::occlusion);
}

// The world as the water mirrors it. Every face is tested by depth here, whatever the picture's own
// order: that one is the eye's.
void VulkanBackend::draw_mirrored(VkCommandBuffer commands, DrawConstants constants, const FrameSlot &slot) {
    constants.flags = (constants.flags & ~(draw_occlusion | draw_ripples | draw_reflections)) | draw_mirror;
    water_->begin_mirror(commands);
    bind_world(commands, slot, water_->nothing());
    for (const DrawRun &run : runs_)
        draw_run(commands, constants, run, {run.state.blend, true, run.state.blend == BlendMode::opaque});
    water_->end_mirror(commands);
    mark(commands, GpuPass::mirror);
}

void VulkanBackend::draw_world(VkCommandBuffer commands, const FrameView &view, const FrameSlot &slot) {
    const DrawConstants constants = draw_constants(view);
    if (surfaces_ready_)
        measure_surfaces(commands, constants, slot);
    if ((constants.flags & draw_reflections) != 0 && !runs_.empty() && vertices_)
        draw_mirrored(commands, constants, slot);
    const GpuImage *kept = style_.kept && *style_.kept < kept_.size() && kept_[*style_.kept] ? &kept_[*style_.kept] : nullptr;
    if (kept)
        draw_kept(commands, *kept);
    transition(commands, target_.image(), VK_IMAGE_ASPECT_COLOR_BIT, target_layout_,
               VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    transition(commands, depth_.image(), VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
               VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    target_layout_ = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    // The pass keeps the target and starts depth empty: each update is a complete face list.
    begin_pass(commands, pipelines_->render_pass(), world_framebuffer_);
    if (!kept) {
        VkClearAttachment clear{};
        clear.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        clear.clearValue.color = {
            {clear_channel(style_.color[0]), clear_channel(style_.color[1]), clear_channel(style_.color[2]), 1}};
        const ImageShape &shape = target_.shape();
        const VkClearRect rect{{{0, 0}, {shape.width, shape.height}}, 0, 1};
        vkCmdClearAttachments(commands, 1, &clear, 1, &rect);
    }
    if (!runs_.empty() && vertices_)
        draw_runs(commands, constants, slot);
    vkCmdEndRenderPass(commands);
    mark(commands, GpuPass::world);
}

// A picture kept before, over the whole target: scaled to its height and centred,
// if the target has changed size since.
void VulkanBackend::draw_kept(VkCommandBuffer commands, const GpuImage &kept) {
    transition(commands, target_.image(), VK_IMAGE_ASPECT_COLOR_BIT, target_layout_, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    target_layout_ = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    const VkClearColorValue black{};
    const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(commands, target_.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
    transition(commands, target_.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    const ImageShape &from = kept.shape(), &to = target_.shape();
    // Both as wide as the narrower of the two is, in the kept picture's pixels.
    const auto kept_width = static_cast<int32_t>(from.width), kept_height = static_cast<int32_t>(from.height);
    const auto width = static_cast<int32_t>(to.width), height = static_cast<int32_t>(to.height);
    const int32_t shown = std::min(kept_width, static_cast<int32_t>(std::int64_t{width} * kept_height / height));
    const auto drawn = static_cast<int32_t>(std::int64_t{shown} * height / kept_height);
    VkImageBlit blit{};
    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[0] = {(kept_width - shown) / 2, 0, 0};
    blit.srcOffsets[1] = {(kept_width - shown) / 2 + shown, kept_height, 1};
    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.dstOffsets[0] = {(width - drawn) / 2, 0, 0};
    blit.dstOffsets[1] = {(width - drawn) / 2 + drawn, height, 1};
    vkCmdBlitImage(commands, kept.image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target_.image(),
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
}

// What every run draws with. water: water_'s pictures, or nothing.
void VulkanBackend::bind_world(VkCommandBuffer commands, const FrameSlot &slot, VkDescriptorSet water) {
    const VkDeviceSize offset = 0;
    VkBuffer buffer = vertices_.buffer();
    vkCmdBindVertexBuffers(commands, 0, 1, &buffer, &offset);
    const std::array<VkDescriptorSet, 3> sets = {slot.descriptors, occlusion_->occlusion_set(), water};
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelines_->layout(), 0,
                            static_cast<uint32_t>(sets.size()), sets.data(), 0, nullptr);
}

void VulkanBackend::draw_runs(VkCommandBuffer commands, DrawConstants constants, const FrameSlot &slot) {
    bind_world(commands, slot, water_->pictures());
    for (const DrawRun &run : runs_)
        draw_run(commands, constants, run, run.state);
}

// The run's faces in state, which may not be its own.
void VulkanBackend::draw_run(VkCommandBuffer commands, DrawConstants constants, const DrawRun &run, DrawState state) {
    constants.blend = static_cast<uint32_t>(state.blend);
    const uint32_t base_flags = constants.flags;
    for (const BlendPass &pass : blend_passes(state.blend)) {
        VkPipeline pipeline = pipelines_->pipeline({pass.equation, state.depth_test, state.depth_write});
        if (!pipeline)
            continue;
        constants.flags = base_flags | pass.flags;
        vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdPushConstants(commands, pipelines_->layout(), VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof constants, &constants);
        vkCmdDraw(commands, run.vertex_count, 1, run.first_vertex, 0);
    }
}

PictureRect VulkanBackend::window_rect(VkExtent2D extent) const {
    return picture_rect({render_width, render_height, (logical_width_ - render_width) / 2},
                        static_cast<int>(extent.width), static_cast<int>(extent.height));
}

// What the window shows, in layout (TRANSFER_SRC_OPTIMAL for a blit,
// SHADER_READ_ONLY_OPTIMAL for a screen shader): the target, or its average
// when supersampling.
const GpuImage &VulkanBackend::shown_picture(VkCommandBuffer commands, VkImageLayout layout) {
    if (!downsampled_) {
        transition(commands, target_.image(), VK_IMAGE_ASPECT_COLOR_BIT, target_layout_, layout);
        target_layout_ = layout;
        return target_;
    }
    transition(commands, target_.image(), VK_IMAGE_ASPECT_COLOR_BIT, target_layout_,
               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    target_layout_ = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    downsample_->record(commands);
    if (layout != VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL)
        transition(commands, downsample_->picture().image(), VK_IMAGE_ASPECT_COLOR_BIT,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, layout);
    return downsample_->picture();
}

// The picture into the window image, left in TRANSFER_DST_OPTIMAL: through the
// screen shader when one is chosen and can draw, blitted otherwise.
void VulkanBackend::show_picture(VkCommandBuffer commands, const SwapchainImage &image) {
    const VkExtent2D extent = swapchain_->extent();
    if (options_.screen_shader != ScreenShader::None && screen_) {
        const ScreenDraw draw{
            options_.screen_shader,
            &shown_picture(commands, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL),
            static_cast<uint32_t>(logical_width_),
            image.image,
            image.framebuffer,
            swapchain_->format(),
            window_rect(extent),
            options_.hyllian,
        };
        if (screen_->record(commands, static_cast<uint32_t>(frame_number_ % frames_in_flight), draw))
            return;
    }
    blit_to(commands, shown_picture(commands, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL), image.image, extent);
}

// Letterboxes source (in TRANSFER_SRC_OPTIMAL) into a swapchain image: nearest
// at whole multiples, smoothed otherwise.
void VulkanBackend::blit_to(VkCommandBuffer commands, const GpuImage &source_image, VkImage image, VkExtent2D extent) {
    transition(commands, image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    const VkClearColorValue black{};
    const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdClearColorImage(commands, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
    // The blit must wait for the clear: unordered, a GPU may run them together and black out part of the picture.
    transition(commands, image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    const PictureRect rect = window_rect(extent);
    const ImageShape &source = source_image.shape();
    if (rect.width > 0 && rect.height > 0) {
        VkImageBlit blit{};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.srcOffsets[1] = {static_cast<int32_t>(source.width), static_cast<int32_t>(source.height), 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        blit.dstOffsets[0] = {rect.x, rect.y, 0};
        blit.dstOffsets[1] = {rect.x + rect.width, rect.y + rect.height, 1};
        const bool whole = rect.width % static_cast<int>(source.width) == 0 &&
                           rect.height % static_cast<int>(source.height) == 0;
        const bool can_smooth = format_supports(device_->physical(), source.format,
                                                VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT);
        vkCmdBlitImage(commands, source_image.image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, image,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                       whole || !can_smooth ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    }
}

// The interface's textures and triangles for this slot, outside any pass: its
// pass is made with its first frame, once there is a window to draw it to.
void VulkanBackend::prepare_ui(VkCommandBuffer commands, const verdite::ui::Frame *ui) {
    if (!ui || !swapchain_ || ui_failed_)
        return;
    if (!ui_) {
        ui_ = UiPass::create(*device_, swapchain_->render_pass(), frames_in_flight);
        ui_failed_ = !ui_;
        if (!ui_)
            return;
    }
    ui_->prepare(commands, static_cast<int>(frame_number_ % frames_in_flight), *ui);
}

// The interface over the picture; then the image goes to the window.
void VulkanBackend::draw_interface(VkCommandBuffer commands, const SwapchainImage &image, const verdite::ui::Frame *ui) {
    if (!ui_ || !ui || ui->draws.empty()) {
        transition(commands, image.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        return;
    }
    transition(commands, image.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
               VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    begin_pass(commands, swapchain_->render_pass(), *image.framebuffer);
    ui_->draw(commands, static_cast<int>(frame_number_ % frames_in_flight), *ui, image.framebuffer->extent());
    vkCmdEndRenderPass(commands);
    transition(commands, image.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
               VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
}

// The next slot, its last use done, recording, with the view's data in it. Null: nothing can be drawn now.
FrameSlot *VulkanBackend::begin_frame(const FrameView &view) {
    if (!flush_layers())
        std::fprintf(stderr, "[vulkan] cannot upload textures\n");
    const auto index = static_cast<uint32_t>(frame_number_ % frames_in_flight);
    FrameSlot &slot = slots_[index];
    if (!waited([&] { return wait_for_fences(device_->device(), std::span(&slot.done, 1), wait_tick_); }))
        return nullptr;
    if (const std::optional<PassTimes> times = timer_ ? timer_->take(index) : std::nullopt)
        pass_times_.push_back(*times);
    if (!write_motions(slot, view.motions) || !write_light_sets(slot, view.light_sets) ||
        !write_point_lights(slot, view.point_lights) ||
        vkResetCommandBuffer(slot.commands, 0) != VK_SUCCESS)
        return nullptr;
    VkCommandBufferBeginInfo begin{};
    begin.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    return vkBeginCommandBuffer(slot.commands, &begin) == VK_SUCCESS ? &slot : nullptr;
}

// Submits the slot's commands, waiting for image's turn and signalling it is drawn; none without a window.
bool VulkanBackend::end_frame(FrameSlot &slot, const SwapchainImage *image) {
    if (vkEndCommandBuffer(slot.commands) != VK_SUCCESS || vkResetFences(device_->device(), 1, &slot.done) != VK_SUCCESS)
        return false;
    const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo submit{};
    submit.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submit.waitSemaphoreCount = image ? 1 : 0;
    submit.pWaitSemaphores = &slot.acquired;
    submit.pWaitDstStageMask = &wait_stage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &slot.commands;
    submit.signalSemaphoreCount = image ? 1 : 0;
    submit.pSignalSemaphores = image ? &image->ready_to_present : nullptr;
    if (vkQueueSubmit(device_->queue(), 1, &submit, slot.done) != VK_SUCCESS) {
        std::fprintf(stderr, "[vulkan] submit failed\n");
        return false;
    }
    if (timer_)
        timer_->submitted();
    ++frame_number_;
    return true;
}

// The passes of the frame begun, timed if the note asks for it.
void VulkanBackend::time_passes(VkCommandBuffer commands, const PresentNote &note) {
    if (!note.time_passes || timer_failed_)
        return;
    if (!timer_) {
        timer_ = PassTimer::create(*device_, frames_in_flight);
        timer_failed_ = !timer_;
        if (!timer_) {
            std::fprintf(stderr, "[vulkan] the GPU keeps no time: its passes are not timed\n");
            return;
        }
    }
    timer_->begin(commands, static_cast<uint32_t>(frame_number_ % frames_in_flight), note.number);
}

void VulkanBackend::draw(const FrameView &view) {
    FrameSlot *slot = begin_frame(view);
    if (!slot)
        return;
    draw_world(slot->commands, view, *slot);
    frame_drawn_ = end_frame(*slot, nullptr);
}

void VulkanBackend::present(const FrameView &view, int window_width, int window_height, const verdite::ui::Frame *ui) {
    if (!swapchain_) {
        draw(view);
        return;
    }
    if (window_width <= 0 || window_height <= 0)
        return;
    const PresentNote note = std::exchange(note_, std::nullopt).value_or(PresentNote{});
    FrameSlot *slot = begin_frame(view);
    if (!slot)
        return;
    const PresentPacing pacing = options_.vsync ? PresentPacing::Vsync : PresentPacing::Immediate;
    if (!swapchain_->fit(static_cast<uint32_t>(window_width), static_cast<uint32_t>(window_height), pacing))
        return;
    const bool records = ready_recorder();
    const std::optional<SwapchainImage> image = waited([&] { return swapchain_->acquire(slot->acquired, wait_tick_); });
    if (!image)
        return;   // rebuilt next time
    time_passes(slot->commands, note);
    prepare_ui(slot->commands, ui);
    if (!frame_drawn_ || view.reproject)
        draw_world(slot->commands, view, *slot);
    show_picture(slot->commands, *image);
    mark(slot->commands, GpuPass::picture);
    draw_interface(slot->commands, *image, ui);
    mark(slot->commands, GpuPass::interface);
    if (records)
        record_window(slot->commands, *image, note.number);
    if (window_copy_ == WindowCopy::Wanted)
        copy_window(slot->commands, *image);
    frame_drawn_ = end_frame(*slot, &*image);
    if (frame_drawn_)
        waited([&] { return swapchain_->present(*image); });
}

// Whether this present goes into the recorder's ring, which is made for the window and the rate first.
bool VulkanBackend::ready_recorder() {
    const VkExtent2D window = swapchain_->extent();
    const bool same = window.width == steady_window_.width && window.height == steady_window_.height;
    steady_window_ = window;
    steady_presents_ = same ? std::min(steady_presents_ + 1, steady_window_presents) : 0;
    if (recorder_held_ || !swapchain_->readable() || (!ring_ && recording_.seconds <= 0))
        return false;
    if (!ring_)
        ring_ = std::make_unique<PictureRing>(*device_);
    if (ring_->fits(recording_, window))
        return recording_.seconds > 0;
    if (steady_presents_ < steady_window_presents || !wait_for_frames())
        return false;
    if (ring_->fit(recording_, window))
        return true;
    if (recording_.seconds > 0)
        std::fprintf(stderr, "[vulkan] no memory to keep the last pictures: the flash recorder is off\n");
    return false;
}

// The finished image, still to be presented, into the ring.
void VulkanBackend::record_window(VkCommandBuffer commands, const SwapchainImage &image, std::uint64_t number) {
    transition(commands, image.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    ring_->record(commands, image.image, number);
    transition(commands, image.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    mark(commands, GpuPass::recorder);
}

std::vector<std::uint64_t> VulkanBackend::hold_recorded() {
    if (!ring_ || !wait_for_frames())
        return {};
    recorder_held_ = true;
    return ring_->numbers();
}

// The finished image, still to be presented, into window_texels_.
void VulkanBackend::copy_window(VkCommandBuffer commands, const SwapchainImage &image) {
    window_copy_ = WindowCopy::None;
    window_extent_ = swapchain_->extent();
    if (!swapchain_->readable())
        return;
    window_texels_ = GpuBuffer::create(device_->allocator(),
                                       VkDeviceSize{window_extent_.width} * window_extent_.height * 4,
                                       VK_BUFFER_USAGE_TRANSFER_DST_BIT, BufferAccess::HostReads);
    if (!window_texels_ || !window_texels_.data())
        return;
    transition(commands, image.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy copy{};
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageExtent = {window_extent_.width, window_extent_.height, 1};
    vkCmdCopyImageToBuffer(commands, image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, window_texels_.buffer(), 1,
                           &copy);
    transition(commands, image.image, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
               VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    window_copy_ = WindowCopy::Made;
}

std::optional<Image> VulkanBackend::take_window_copy() {
    if (window_copy_ != WindowCopy::Made || !wait_for_frames())
        return std::nullopt;
    window_copy_ = WindowCopy::None;
    window_texels_.invalidate();
    const std::size_t count = std::size_t{window_extent_.width} * window_extent_.height;
    Image out{window_extent_.width, window_extent_.height, std::vector<u8>(count * 4)};
    std::memcpy(out.rgba.data(), window_texels_.data(), count * 4);
    window_texels_ = {};
    const bool blue_first = swapchain_->format() == VK_FORMAT_B8G8R8A8_UNORM;
    for (std::size_t i = 0; blue_first && i < count; ++i)
        std::swap(out.rgba[i * 4], out.rgba[i * 4 + 2]);
    return out;
}

std::optional<Image> VulkanBackend::capture() {
    if (!target_ || !wait_for_frames())
        return std::nullopt;
    const ImageShape &shape = target_.shape();
    const bool fifteen_bit = shape.format == classic_format;
    const VkDeviceSize texel_bytes = fifteen_bit ? 2 : 4;
    GpuBuffer readback = GpuBuffer::create(device_->allocator(), VkDeviceSize{shape.width} * shape.height * texel_bytes,
                                           VK_BUFFER_USAGE_TRANSFER_DST_BIT, BufferAccess::HostReads);
    if (!readback || !readback.data())
        return std::nullopt;
    const VkImageLayout layout = target_layout_;
    const bool copied = device_->run_now([&](VkCommandBuffer commands) {
        transition(commands, target_.image(), VK_IMAGE_ASPECT_COLOR_BIT, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.imageExtent = {shape.width, shape.height, 1};
        vkCmdCopyImageToBuffer(commands, target_.image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback.buffer(), 1,
                               &copy);
    });
    target_layout_ = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    if (!copied)
        return std::nullopt;
    readback.invalidate();
    Image out{shape.width, shape.height, {}};
    out.rgba.resize(std::size_t{shape.width} * shape.height * 4);
    const auto *bytes = static_cast<const u8 *>(readback.data());
    for (std::size_t i = 0; i < std::size_t{shape.width} * shape.height; ++i) {
        if (!fifteen_bit) {
            std::memcpy(&out.rgba[i * 4], bytes + i * 4, 4);
            continue;
        }
        // A1R5G5B5: alpha in bit 15, then red, green, blue.
        const uint32_t texel = bytes[i * 2] | (uint32_t{bytes[i * 2 + 1]} << 8);
        out.rgba[i * 4] = expand5((texel >> 10) & color5_max);
        out.rgba[i * 4 + 1] = expand5((texel >> 5) & color5_max);
        out.rgba[i * 4 + 2] = expand5(texel & color5_max);
        out.rgba[i * 4 + 3] = 255;
    }
    return out;
}
bool VulkanBackend::keep(u8 slot) {
    if (slot >= kept_.size() || !target_ || !wait_for_frames())
        return false;
    ImageShape shape = target_.shape();
    shape.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    GpuImage kept = GpuImage::create(device_->device(), device_->allocator(), shape);
    if (!kept)
        return false;
    const VkImageLayout layout = target_layout_;
    const bool copied = device_->run_now([&](VkCommandBuffer commands) {
        transition(commands, target_.image(), VK_IMAGE_ASPECT_COLOR_BIT, layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        transition(commands, kept.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageCopy copy{};
        copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        copy.extent = {shape.width, shape.height, 1};
        vkCmdCopyImage(commands, target_.image(), VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, kept.image(),
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        transition(commands, kept.image(), VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    });
    target_layout_ = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    if (copied)
        kept_[slot] = std::move(kept);
    return copied;
}
} // namespace

BackendStart make_vulkan_backend(SDL_Window *window, const std::filesystem::path &pipeline_cache_file) {
    VulkanDeviceStart device = VulkanDevice::create(window, pipeline_cache_file);
    if (!device.device)
        return {nullptr, "Vulkan: " + device.error};
    auto backend = std::make_unique<VulkanBackend>(std::move(device.device), window);
    std::string error;
    if (!backend->start(error))
        return {nullptr, "Vulkan: " + error};
    return {std::move(backend), {}};
}
} // namespace kf
