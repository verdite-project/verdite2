#include <kf/platform/gear_compare.h>

#include <array>

namespace kf {
namespace {
GearCompareOptions options;

struct Group {
    int heading;
    int first, count;
};
constexpr Group offense{KF_GEAR_ROW_OFFENSE, KF_GEAR_ATTACK, 8};
constexpr Group defense{KF_GEAR_ROW_DEFENSE, KF_GEAR_DEFENSE, 9};

class RowWriter {
public:
    RowWriter(KfGearRow *rows, int capacity) : rows_(rows), capacity_(rows ? capacity : 0) {}
    void add(int kind, int stat, long before, long after) {
        if (count_ < capacity_)
            rows_[count_] = {kind, stat, before, after};
        ++count_;
    }
    int written() const { return count_ < capacity_ ? count_ : capacity_; }

private:
    KfGearRow *rows_;
    int capacity_;
    int count_ = 0;
};

bool changes(const KfGearStats &before, const KfGearStats &after, int stat) {
    return before.values[stat] != after.values[stat];
}

void add_group(RowWriter &out, const KfGearStats &before, const KfGearStats &after, const Group &group) {
    bool any = false;
    long total_before = 0, total_after = 0;
    for (int stat = group.first; stat < group.first + group.count; ++stat) {
        any = any || changes(before, after, stat);
        total_before += before.values[stat];
        total_after += after.values[stat];
    }
    if (!any)
        return;
    out.add(group.heading, 0, 0, 0);
    for (int stat = group.first; stat < group.first + group.count; ++stat)
        if (changes(before, after, stat))
            out.add(KF_GEAR_ROW_STAT, stat, before.values[stat], after.values[stat]);
    out.add(KF_GEAR_ROW_TOTAL, 0, total_before, total_after);
}
} // namespace

void gear_compare_set_options(const GearCompareOptions &changed) { options = changed; }
} // namespace kf

extern "C" int kf_gear_compare_rows(const KfGearStats *before, const KfGearStats *after, KfGearRow *rows,
                                    int capacity) {
    if (!kf::options.enabled || !before || !after)
        return 0;
    kf::RowWriter out(rows, capacity);
    for (const int stat : std::array<int, 2>{KF_GEAR_POWER, KF_GEAR_MAGIC})
        if (kf::changes(*before, *after, stat))
            out.add(KF_GEAR_ROW_STAT, stat, before->values[stat], after->values[stat]);
    kf::add_group(out, *before, *after, kf::offense);
    kf::add_group(out, *before, *after, kf::defense);
    return out.written();
}
