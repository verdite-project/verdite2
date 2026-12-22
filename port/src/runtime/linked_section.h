#ifndef KF_RUNTIME_LINKED_SECTION_H
#define KF_RUNTIME_LINKED_SECTION_H

// Where the linker put a named section of the game's globals (the program
// wrappers' kf_<program>_data and _bss), so a program's globals can be reset the
// way loading its executable did. A section nothing was put in is empty.
//
//     KF_LINKED_SECTIONS(game)               at file scope, in one file
//     LinkedSection data = KF_LINKED_DATA(game);
//
// Macros, because the linker's symbols are named after the section.

#include <cstddef>

namespace kf::psx {
struct LinkedSection {
    char *start = nullptr, *stop = nullptr;
    std::size_t size() const { return static_cast<std::size_t>(stop - start); }
};

// A program's globals: what its executable's data and BSS were.
struct LinkedGlobals {
    LinkedSection data, bss;
};

// The host program as loaded, whole: its code, constants and globals.
LinkedSection linked_program();

#ifdef _WIN32
// The section holding end, up to it. PE has no symbols for a section's bounds,
// but "$z" sorts end after everything else in the section, and the image's own
// section table says where the section starts.
LinkedSection linked_section_to(char *end);

#define KF_LINKED_PRAGMA(text) _Pragma(#text)
#define KF_LINKED_SECTIONS(name)                                                                     \
    KF_LINKED_PRAGMA(clang section bss = "kf_" #name "_bss$z" data = "kf_" #name "_data$z")          \
    namespace {                                                                                      \
    char kf_end_of_##name##_data[16] = {1}; /* not zero, or it would be bss */                       \
    char kf_end_of_##name##_bss[16];                                                                 \
    }                                                                                                \
    KF_LINKED_PRAGMA(clang section bss = "" data = "")
#define KF_LINKED_DATA(name) ::kf::psx::linked_section_to(kf_end_of_##name##_data)
#define KF_LINKED_BSS(name) ::kf::psx::linked_section_to(kf_end_of_##name##_bss)
#else
#define KF_LINKED_SECTIONS(name)                                         \
    extern "C" __attribute__((weak)) char __start_kf_##name##_data[];   \
    extern "C" __attribute__((weak)) char __stop_kf_##name##_data[];    \
    extern "C" __attribute__((weak)) char __start_kf_##name##_bss[];    \
    extern "C" __attribute__((weak)) char __stop_kf_##name##_bss[];
#define KF_LINKED_DATA(name) ::kf::psx::LinkedSection{__start_kf_##name##_data, __stop_kf_##name##_data}
#define KF_LINKED_BSS(name) ::kf::psx::LinkedSection{__start_kf_##name##_bss, __stop_kf_##name##_bss}
#endif
} // namespace kf::psx

#endif // KF_RUNTIME_LINKED_SECTION_H
