// Unit tests for the gear comparison's rows (port/include/kf/platform/gear_compare.h).
#include <kf/platform/gear_compare.h>

#include <cstdio>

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
    KfGearStats before{}, after{};
    for (int i = 0; i < KF_GEAR_STAT_COUNT; ++i)
        before.values[i] = after.values[i] = 10;
    KfGearRow rows[32];
    expect(kf_gear_compare_rows(&before, &after, rows, 32) == 0, "nothing changes: no rows");

    after.values[KF_GEAR_ATTACK + 0] = 25; // slash
    after.values[KF_GEAR_ATTACK + 2] = 5;  // stab
    int count = kf_gear_compare_rows(&before, &after, rows, 32);
    expect(count == 4, "offense heading, two stats, its total");
    expect(rows[0].kind == KF_GEAR_ROW_OFFENSE, "heading first");
    expect(rows[1].kind == KF_GEAR_ROW_STAT && rows[1].stat == KF_GEAR_ATTACK && rows[1].after == 25, "slash");
    expect(rows[2].stat == KF_GEAR_ATTACK + 2 && rows[2].before == 10 && rows[2].after == 5, "stab");
    expect(rows[3].kind == KF_GEAR_ROW_TOTAL && rows[3].before == 80 && rows[3].after == 90, "total of all eight");

    after.values[KF_GEAR_POWER] = 12;
    after.values[KF_GEAR_DEFENSE + 8] = 3;
    count = kf_gear_compare_rows(&before, &after, rows, 32);
    expect(count == 8 && rows[0].stat == KF_GEAR_POWER && rows[5].kind == KF_GEAR_ROW_DEFENSE &&
               rows[7].kind == KF_GEAR_ROW_TOTAL && rows[7].after == 83,
           "power first, then offense, then defense with its total");
    expect(kf_gear_compare_rows(&before, &after, rows, 3) == 3, "cut to capacity");

    kf::gear_compare_set_options({false});
    expect(kf_gear_compare_rows(&before, &after, rows, 32) == -1, "off: no panel");
    if (failures == 0)
        std::printf("gear compare: all passed\n");
    return failures == 0 ? 0 : 1;
}
