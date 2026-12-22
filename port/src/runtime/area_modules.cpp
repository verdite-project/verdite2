// GAME's region code modules. Retail read FDAT.T entry 3 * region + 2 over
// rsc_hook_list and called the 32-slot table at its start. The port links each
// module's C source (namespace kf_game::fdatNN, sections kf_fdatNN_data/_bss)
// and resets its globals on load instead.
#include "linked_section.h"
#include "runtime.h"

#include <kf/psx/sdk.h>

#include <array>
#include <cstddef>
#include <vector>

#define KF_AREA_MODULE(name)                  \
    namespace kf_game::name {                 \
    extern void (*area_dispatch_table[32])(); \
    }                                         \
    KF_LINKED_SECTIONS(name)
KF_AREA_MODULE(fdat02)
KF_AREA_MODULE(fdat05)
KF_AREA_MODULE(fdat08)
KF_AREA_MODULE(fdat11)
KF_AREA_MODULE(fdat14)
KF_AREA_MODULE(fdat17)
KF_AREA_MODULE(fdat20)
KF_AREA_MODULE(fdat23)
#undef KF_AREA_MODULE

namespace {
struct AreaModule {
    void (**dispatch_table)();
    kf::psx::LinkedSection data, bss;
    std::vector<char> initial_data;
    bool captured;
};

#define KF_AREA_ENTRY(name) {kf_game::name::area_dispatch_table, KF_LINKED_DATA(name), KF_LINKED_BSS(name), {}, false}
// Indexed by region: FDAT.T entry 3 * region + 2 is image FDAT(3 * region + 2).
std::array<AreaModule, kf::psx::area_module_count> modules = {{
    KF_AREA_ENTRY(fdat02), KF_AREA_ENTRY(fdat05), KF_AREA_ENTRY(fdat08), KF_AREA_ENTRY(fdat11),
    KF_AREA_ENTRY(fdat14), KF_AREA_ENTRY(fdat17), KF_AREA_ENTRY(fdat20), KF_AREA_ENTRY(fdat23),
}};
#undef KF_AREA_ENTRY

// Module globals are written by original code that the sanitizer instruments
// differently; copy them byte by byte like the program sections.
__attribute__((no_sanitize("address"))) void copy_bytes(char *destination, const char *source,
                                                        std::size_t size) {
    for (std::size_t i = 0; i < size; ++i)
        destination[i] = source[i];
}

__attribute__((no_sanitize("address"))) void clear_bytes(char *destination, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i)
        destination[i] = 0;
}
} // namespace

kf::psx::LinkedGlobals kf::psx::area_module_globals(std::size_t region) {
    const AreaModule &module = modules.at(region);
    return {module.data, module.bss};
}

void (**kf_psx_load_area_module(int region))() {
    if (region < 0 || static_cast<std::size_t>(region) >= modules.size())
        return nullptr;
    AreaModule &module = modules[static_cast<std::size_t>(region)];
    // The first load sees the linked initial values.
    if (!module.captured) {
        module.initial_data.resize(module.data.size());
        copy_bytes(module.initial_data.data(), module.data.start, module.initial_data.size());
        module.captured = true;
    }
    copy_bytes(module.data.start, module.initial_data.data(), module.initial_data.size());
    clear_bytes(module.bss.start, module.bss.size());
    return module.dispatch_table;
}
