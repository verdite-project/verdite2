// GAME's menus and the host's one MenuPointer.
#include <kf/platform/host.h>
#include <kf/platform/menu_pointer.h>
#include <kf/platform/menu_pointer_hooks.h>

extern "C" void kf_hook_menu_frame_begin() { kf::host_menu_pointer().begin_frame(); }

extern "C" void kf_hook_menu_frame_shown() { kf::host_menu_pointer().frame_shown(kf::host_clock_ns()); }

extern "C" void kf_hook_menu_widget() { kf::host_menu_pointer().begin_widget(); }

extern "C" void kf_hook_menu_row(int row, int x, int y, int width, int height) {
    kf::host_menu_pointer().add_row(row, {x, y, width, height});
}

extern "C" void kf_hook_menu_area(int x, int y, int width, int height) {
    kf::host_menu_pointer().add_area({x, y, width, height});
}

extern "C" KfMenuPointerRead kf_hook_menu_pointer_read(int pad) {
    using kf::MenuPointer;
    const auto did = pad == KF_MENU_PAD_ANSWERED ? MenuPointer::Pad::answered
                     : pad == KF_MENU_PAD_MOVED  ? MenuPointer::Pad::moved
                                                 : MenuPointer::Pad::idle;
    const MenuPointer::Read asked = kf::host_menu_pointer().read(did, kf::host_clock_ns());
    const int press = asked.press == MenuPointer::Press::confirm ? KF_MENU_POINTER_CONFIRM
                      : asked.press == MenuPointer::Press::back  ? KF_MENU_POINTER_BACK
                                                                 : KF_MENU_POINTER_NONE;
    return {asked.row.value_or(-1), press, asked.scroll};
}
