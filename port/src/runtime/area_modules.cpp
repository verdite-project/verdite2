// GAME's region code modules. Retail read FDAT.T entry 3 * region + 2 over
// rsc_hook_list and called the 32-slot table at its start. The port links each
// module's C source (namespace kf_game::fdatNN, sections kf_fdatNN_data/_bss)
// and resets its globals on load instead.
#include <kf/psx/sdk.h>

#include <array>
#include <cstddef>
#include <vector>

#define KF_AREA_MODULE(name)                                              \
    namespace kf_game::name {                                             \
    extern void (*area_dispatch_table[32])();                             \
    }                                                                     \
    extern "C" __attribute__((weak)) char __start_kf_##name##_data[];    \
    extern "C" __attribute__((weak)) char __stop_kf_##name##_data[];     \
    extern "C" __attribute__((weak)) char __start_kf_##name##_bss[];     \
    extern "C" __attribute__((weak)) char __stop_kf_##name##_bss[];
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
    char *data_start, *data_stop, *bss_start, *bss_stop;
    std::vector<char> initial_data;
    bool captured;
};

#define KF_AREA_ENTRY(name)                                                       \
    {kf_game::name::area_dispatch_table, __start_kf_##name##_data,               \
     __stop_kf_##name##_data, __start_kf_##name##_bss, __stop_kf_##name##_bss, {}, false}
// Indexed by region: FDAT.T entry 3 * region + 2 is image FDAT(3 * region + 2).
std::array<AreaModule, 8> modules = {{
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

void (**kf_psx_load_area_module(long region))() {
    if (region < 0 || static_cast<std::size_t>(region) >= modules.size())
        return nullptr;
    AreaModule &module = modules[static_cast<std::size_t>(region)];
    if (module.data_start && module.data_stop) {
        auto size = static_cast<std::size_t>(module.data_stop - module.data_start);
        // The first load sees the linked initial values.
        if (!module.captured) {
            module.initial_data.resize(size);
            copy_bytes(module.initial_data.data(), module.data_start, size);
            module.captured = true;
        }
        copy_bytes(module.data_start, module.initial_data.data(), size);
    }
    if (module.bss_start && module.bss_stop)
        clear_bytes(module.bss_start, static_cast<std::size_t>(module.bss_stop - module.bss_start));
    return module.dispatch_table;
}
