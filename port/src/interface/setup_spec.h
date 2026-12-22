#ifndef KF_INTERFACE_SETUP_SPEC_H
#define KF_INTERFACE_SETUP_SPEC_H

// What the first run's setup asks: main's (its config/onboarding.json), as a
// verdite::SetupSpec over the settings window's options. The wording, the
// tiers and what each writes are here; how it is walked through is
// verdite/setup.h's and how it looks setup_window.cpp's. No SDL, so it tests
// on its own.

#include "settings_options.h"

#include <verdite/setup.h>

#include <optional>

namespace kf {
// The display the window is on, in its pixels.
struct SetupMonitor {
    int width_px = 0, height_px = 0;
    float refresh_hz = 0; // 0: not known
};

enum class SetupRun : unsigned char {
    first, // before the first game
    again, // from the settings
};

// The pages for a player with these settings. On a first run whose display was
// never set, every preset but Original starts from the monitor's shape, height
// and rate; after that, from what is set. No monitor known: as set.
[[nodiscard]] verdite::SetupSpec setup_spec(const Settings &now, SetupRun run,
                                            const std::optional<SetupMonitor> &monitor);

// The options the pages name: the settings window's, and those it has no row
// for. Every row can be set whatever the others hold, as the choices are made
// together.
[[nodiscard]] std::vector<verdite::OptionPage> setup_option_pages(SettingsAccess access);

// Raised to ask everyone again; interface.setup_seen holds the last one finished or skipped.
inline constexpr int setup_version = 1;
} // namespace kf

#endif // KF_INTERFACE_SETUP_SPEC_H
