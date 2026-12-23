#ifndef KF_RENDERER_PICTURE_RING_SIZE_H
#define KF_RENDERER_PICTURE_RING_SIZE_H
// How large a ring of the last seconds of pictures may be, and how it is shaped
// to fit: Holyland's flash_ring.h. Two seconds at 540 rows are 240 MB at 60
// pictures a second and 2 GB at 500, so past what the GPU can spare the pictures
// are made smaller first, down to 270 rows, and only then fewer.
#include <cstdint>

namespace kf {
enum class GpuKind : std::uint8_t { own_memory, shared_memory };

// The most bytes on a GPU with this much memory of its own (0: not known): a
// sixteenth of it, between 64 and 512 MB, and at most 128 MB of memory the
// system shares.
std::uint64_t picture_ring_budget(std::uint64_t gpu_memory_bytes, GpuKind kind);

struct PictureRingSize {
    std::uint32_t width = 0, height = 0; // of each picture, in RGBA8 pixels; the width even
    std::uint32_t pictures = 0;          // 0: no ring
    std::uint64_t bytes() const { return std::uint64_t{width} * height * 4 * pictures; }
    bool operator==(const PictureRingSize &) const = default;
};

struct PictureRingWish {
    float seconds;
    int pictures_per_second; // 60 at least
    std::uint32_t window_width, window_height;
    std::uint64_t most_bytes;
    std::uint32_t most_pictures; // the GPU's most array layers
};
PictureRingSize picture_ring_size(const PictureRingWish &wish);

// The pictures of a ring that stay within most_bytes, when the driver took
// taken_bytes for all of them: it lays a picture out its own way.
std::uint32_t pictures_within(std::uint32_t pictures, std::uint64_t taken_bytes, std::uint64_t most_bytes);

// Whether a ring made for one rate still does at another: it is made again only
// past a third more or less, as that waits for the GPU and forgets the pictures.
bool picture_ring_suits(int made_per_second, int now_per_second);
} // namespace kf

#endif // KF_RENDERER_PICTURE_RING_SIZE_H
