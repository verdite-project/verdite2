#include "linked_section.h"

// From the linker.
extern "C" char __executable_start[]; // NOLINT(bugprone-reserved-identifier)
extern "C" char _end[];

namespace kf::psx {
LinkedSection linked_program() { return {__executable_start, _end}; }
} // namespace kf::psx
