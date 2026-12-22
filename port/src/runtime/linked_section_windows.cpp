#include "linked_section.h"

#include <windows.h>

#include <span>

namespace kf::psx {
LinkedSection linked_section_to(char *end) {
    // The program's own module is where it is loaded, starting with its headers.
    char *const image = reinterpret_cast<char *>(GetModuleHandleA(nullptr));
    const auto *headers =
        reinterpret_cast<const IMAGE_NT_HEADERS *>(image + reinterpret_cast<const IMAGE_DOS_HEADER *>(image)->e_lfanew);
    for (const IMAGE_SECTION_HEADER &section : std::span(IMAGE_FIRST_SECTION(headers), headers->FileHeader.NumberOfSections)) {
        char *const start = image + section.VirtualAddress;
        if (end >= start && end < start + section.Misc.VirtualSize)
            return {start, end};
    }
    return {};
}
} // namespace kf::psx
