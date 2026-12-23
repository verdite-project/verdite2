// Unit tests for what a death goes back to (port/include/kf/platform/death_reload.h).
#include <kf/platform/death_reload.h>

#include <cstdio>

using namespace kf;

namespace {
int failures = 0;

void expect(bool condition, const char *what) {
    if (condition)
        return;
    std::printf("FAIL: %s\n", what);
    ++failures;
}
} // namespace

int main() {
    using Kind = ReloadFrom::Kind;
    const DeathReloadOptions last_used;
    const DeathReloadOptions second{true, 2};
    expect(reload_from(last_used, false, 0) == ReloadFrom{Kind::nothing, 0}, "never saved: the game's own death");
    expect(reload_from(last_used, false, 3) == ReloadFrom{Kind::card_slot, 3}, "the slot last used");
    expect(reload_from(last_used, true, 3) == ReloadFrom{Kind::save_state, 0}, "a save state made since");
    expect(reload_from(second, true, 3) == ReloadFrom{Kind::card_slot, 2}, "a chosen slot goes before both");
    expect(reload_from(second, false, 0) == ReloadFrom{Kind::card_slot, 2}, "and needs no save this session");
    if (failures == 0)
        std::printf("death reload: all passed\n");
    return failures == 0 ? 0 : 1;
}
