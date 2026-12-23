#ifndef KF_INTERFACE_UPDATE_WINDOW_H
#define KF_INTERFACE_UPDATE_WINDOW_H

// The notice of a newer release, "update": opens by itself once a run, when one
// is known (kf/platform/update_check.h), no other window is open and no area
// has been entered, so it never lands on the setup or on play. The Interface
// page of the settings says it after that.

#include "window.h"

namespace kf {
std::unique_ptr<InterfaceWindow> make_update_window();
// The release's page in the player's browser, with a notice if none opened.
void open_download_page(const std::string &page);
} // namespace kf

#endif // KF_INTERFACE_UPDATE_WINDOW_H
