#include <kf/platform/machine_state.h>

#include "machine_part.h"
#include "state_layout.h"

#include <algorithm>
#include <array>
#include <memory>
#include <string_view>
#include <utility>

namespace kf {
namespace {
// Raise when what a block holds changes, or what one of GAME's variables means
// without its size changing: older states are then refused.
constexpr int blocks_version = 2;

// In the order they are put back: the clock before what measures by it.
constexpr std::array parts = {&psx::clock_part,    &psx::memory_part,   &psx::kernel_part, &psx::drive_part,
                              &psx::geometry_part, &psx::graphics_part, &psx::video_part,  &psx::water_part,
                              &psx::sound_part};
} // namespace

std::string machine_layout() { return std::to_string(blocks_version) + "-" + psx::state_layout_fingerprint; }

MachineCapture machine_capture() {
    MachineCapture capture;
    for (const psx::MachinePart *part : parts) {
        verdite::ByteWriter out;
        if (std::string problem = part->capture(out); !problem.empty())
            return {{}, std::move(problem)};
        capture.blocks.push_back({part->name, out.take()});
    }
    return capture;
}

MachineRead machine_read(std::vector<verdite::StateBlock> blocks) {
    // Kept with what is read from it, which borrows.
    const auto kept = std::make_shared<const std::vector<verdite::StateBlock>>(std::move(blocks));
    std::vector<std::function<void()>> steps;
    for (const psx::MachinePart *part : parts) {
        const auto block =
            std::ranges::find_if(*kept, [part](const auto &one) { return one.name == part->name; });
        if (block == kept->end())
            return {nullptr, "the file is damaged"};
        verdite::ByteReader in(block->bytes);
        auto put_back = part->read(in);
        if (!put_back || !in.done())
            return {nullptr, "the file is damaged"};
        steps.push_back(std::move(put_back));
    }
    return {[kept, steps = std::move(steps)] {
                for (const auto &step : steps)
                    step();
            },
            ""};
}
} // namespace kf
