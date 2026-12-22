#include "linked_section.h"

#include <windows.h>

#include <span>

namespace kf::psx {
namespace {
struct Module {
    char *start;
    const IMAGE_NT_HEADERS *headers;
};
// The program's own module is where it is loaded, starting with its headers.
Module own_module() {
    char *const start = reinterpret_cast<char *>(GetModuleHandleA(nullptr));
    return {start, reinterpret_cast<const IMAGE_NT_HEADERS *>(
                       start + reinterpret_cast<const IMAGE_DOS_HEADER *>(start)->e_lfanew)};
}
} // namespace

LinkedSection linked_program() {
    const Module module = own_module();
    return {module.start, module.start + module.headers->OptionalHeader.SizeOfImage};
}

LinkedSection linked_section_to(char *end) {
    const auto [image, headers] = own_module();
    for (const IMAGE_SECTION_HEADER &section : std::span(IMAGE_FIRST_SECTION(headers), headers->FileHeader.NumberOfSections)) {
        char *const start = image + section.VirtualAddress;
        if (end >= start && end < start + section.Misc.VirtualSize)
            return {start, end};
    }
    return {};
}
} // namespace kf::psx
