#ifndef KF_PLATFORM_SETTINGS_APPLY_H
#define KF_PLATFORM_SETTINGS_APPLY_H

// Hands the options to the features they belong to: settings_on_change's
// function in the game. Every feature takes its options at any time; what only
// a start reads is named in docs/verdite-port.md, "Settings".
// Game thread.

#include <kf/platform/settings.h>

namespace kf {
void apply_settings(const Settings &settings);
}

#endif // KF_PLATFORM_SETTINGS_APPLY_H
