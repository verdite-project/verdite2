#ifndef KF_RUNTIME_CARD_PACKETS_H
#define KF_RUNTIME_CARD_PACKETS_H
// Which of a picture's packets are Shortcuts' cards on the HUD, and what the console's
// own drawing could not do for them: a face cropped to its card, and laid over the
// picture in part.

#include <kf/platform/cross_look.h>
#include <kf/renderer/faces.h>

#include <optional>
#include <span>
#include <vector>

namespace kf::psx {
// In the picture's pixels.
struct CropBox {
    float left, top, right, bottom;
};
// The parts of face inside box, as triangles. Every corner's value is blended along the
// edges cut, so the face is not to be drawn in perspective.
[[nodiscard]] std::vector<DrawFace> cropped(const DrawFace &face, const CropBox &box);
// face as look has it.
[[nodiscard]] DrawFace with_look(DrawFace face, const CardLook &look);

class CardPackets {
public:
    struct Marked {
        const void *first, *end; // in the primitive buffer
        CardLook look;
        std::optional<CropBox> inside;
    };
    void forget() { marked_.clear(); }
    void mark(const Marked &packets) { marked_.push_back(packets); }
    // Null for a packet that is no card's.
    [[nodiscard]] const Marked *of(const void *packet) const;

private:
    std::vector<Marked> marked_;
};
} // namespace kf::psx

#endif // KF_RUNTIME_CARD_PACKETS_H
