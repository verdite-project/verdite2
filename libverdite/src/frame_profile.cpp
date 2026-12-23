#include <verdite/frame_profile.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <numeric>
#include <utility>

namespace verdite {
namespace {
constexpr double ns_per_ms = 1e6;

double ms(std::uint64_t ns) { return static_cast<double>(ns) / ns_per_ms; }

// Of sorted values; part 0 to 1.
double percentile(const std::vector<double> &sorted, double part) {
    if (sorted.empty())
        return 0;
    const auto at = static_cast<std::size_t>(static_cast<double>(sorted.size()) * part);
    return sorted[std::min(at, sorted.size() - 1)];
}

double average(const std::vector<double> &values) {
    return values.empty() ? 0
                          : std::accumulate(values.begin(), values.end(), 0.0) / static_cast<double>(values.size());
}

void append_row(std::string &out, const ProfiledFrame &frame, std::string_view name, std::string_view group,
                const SectionTime &time) {
    std::array<char, 256> row{};
    const int length = std::snprintf(row.data(), row.size(), "%llu,%.3f,%.*s,%.*s,%.4f,%.4f,%u\n",
                                     static_cast<unsigned long long>(frame.number), ms(frame.start_ns),
                                     static_cast<int>(name.size()), name.data(), static_cast<int>(group.size()),
                                     group.data(), ms(time.self_ns), ms(time.inclusive_ns), time.calls);
    if (length > 0)
        out.append(row.data(), std::min(static_cast<std::size_t>(length), row.size() - 1));
}

void append_frame(std::string &out, const FrameProfile &profile, const ProfiledFrame &frame) {
    const auto own = [&](std::string_view name, std::uint64_t ns) { append_row(out, frame, name, "Frame", {ns, ns, 1}); };
    for (std::size_t i = 0; i < frame.sections.size(); ++i) {
        const ProfileSection &section = profile.sections()[i];
        if (frame.sections[i].calls > 0 || frame.sections[i].self_ns > 0)
            append_row(out, frame, section.name, section_kind_name(section.kind), frame.sections[i]);
    }
    own("frame.total", frame.total_ns);
    if (frame.gpu_ns.empty())
        return;
    for (std::size_t pass = 0; pass < frame.gpu_ns.size(); ++pass)
        own("gpu." + std::string(profile.gpu_passes()[pass]), frame.gpu_ns[pass]);
    own("gpu.total", frame.gpu_total_ns());
}
} // namespace

std::string_view section_kind_name(SectionKind kind) {
    switch (kind) {
    case SectionKind::game: return "Game";
    case SectionKind::hook: return "Hook";
    case SectionKind::runtime: return "Runtime";
    case SectionKind::swap: return "Gpu";
    case SectionKind::wait: return "Wait";
    }
    return "";
}

std::uint64_t ProfiledFrame::gpu_total_ns() const {
    return std::accumulate(gpu_ns.begin(), gpu_ns.end(), std::uint64_t{0});
}

FrameProfile::FrameProfile(std::span<const ProfileSection> sections, std::span<const std::string_view> gpu_passes,
                           std::size_t most_frames)
    : sections_(sections.begin(), sections.end()), gpu_passes_(gpu_passes.begin(), gpu_passes.end()),
      most_frames_(std::max<std::size_t>(most_frames, 1)), open_count_(sections.size()) {
    current_.sections.resize(sections_.size());
}

void FrameProfile::start(std::uint64_t now_ns) {
    if (recording_)
        return;
    recording_ = true;
    whole_ = false;
    ++session_;
    open_.clear();
    std::ranges::fill(open_count_, 0);
    begin_frame(now_ns);
}

void FrameProfile::stop() { recording_ = false; }

void FrameProfile::begin_frame(std::uint64_t now_ns) {
    current_.start_ns = counted_ns_ = now_ns;
    std::ranges::fill(current_.sections, SectionTime{});
    for (Running &running : open_) {
        running.opened_ns = now_ns;
        ++current_.sections[running.section].calls;
    }
}

// The time since it was last counted is the running section's own.
void FrameProfile::count_running(std::uint64_t now_ns) {
    if (now_ns > counted_ns_)
        current_.sections[open_.empty() ? base_ : open_.back().section].self_ns += now_ns - counted_ns_;
    counted_ns_ = std::max(counted_ns_, now_ns);
}

void FrameProfile::set_base(std::size_t section, std::uint64_t now_ns) {
    if (section >= sections_.size())
        return;
    if (recording_) {
        if (open_.empty())
            count_running(now_ns);
        ++current_.sections[section].calls;
    }
    base_ = section;
}

FrameProfile::Open FrameProfile::open(std::size_t section, std::uint64_t now_ns) {
    if (!recording_ || section >= sections_.size())
        return {}; // of no session: closes nothing
    count_running(now_ns);
    const Open opened{session_, open_.size()};
    open_.push_back({section, now_ns, open_count_[section] == 0});
    ++open_count_[section];
    ++current_.sections[section].calls;
    return opened;
}

void FrameProfile::close_top(std::uint64_t now_ns) {
    const Running top = open_.back();
    open_.pop_back();
    --open_count_[top.section];
    if (top.outermost && now_ns > top.opened_ns)
        current_.sections[top.section].inclusive_ns += now_ns - top.opened_ns;
}

void FrameProfile::close(Open opened, std::uint64_t now_ns) {
    if (!recording_ || opened.session != session_ || opened.depth >= open_.size())
        return;
    count_running(now_ns);
    while (open_.size() > opened.depth)
        close_top(now_ns);
}

void FrameProfile::close_all(std::uint64_t now_ns) {
    if (!recording_)
        return;
    count_running(now_ns);
    while (!open_.empty())
        close_top(now_ns);
    ++session_;
}

void FrameProfile::charge(std::size_t section, std::uint64_t ns, std::uint64_t now_ns) {
    if (!recording_ || section >= sections_.size() || ns == 0)
        return;
    count_running(now_ns);
    SectionTime &running = current_.sections[open_.empty() ? base_ : open_.back().section];
    const std::uint64_t moved = std::min(ns, running.self_ns);
    running.self_ns -= moved;
    SectionTime &other = current_.sections[section];
    other.self_ns += moved;
    other.inclusive_ns += moved;
    ++other.calls;
}

void FrameProfile::end_frame(std::uint64_t number, std::uint64_t now_ns) {
    if (!recording_)
        return;
    count_running(now_ns);
    for (const Running &running : open_)
        if (running.outermost && now_ns > running.opened_ns)
            current_.sections[running.section].inclusive_ns += now_ns - running.opened_ns;
    if (std::exchange(whole_, true) && (frames_.empty() || number > frames_.back().number)) {
        ProfiledFrame done;
        if (frames_.size() >= most_frames_) { // its memory is used again
            done = std::move(frames_.front());
            frames_.pop_front();
        }
        done.number = number;
        done.start_ns = current_.start_ns;
        done.total_ns = counted_ns_ - current_.start_ns;
        done.sections = current_.sections;
        done.gpu_ns.clear();
        done.swap_ns = done.wait_ns = 0;
        for (std::size_t i = 0; i < sections_.size(); ++i) {
            // A base has no opening: its inclusive time is its own.
            done.sections[i].inclusive_ns = std::max(done.sections[i].inclusive_ns, done.sections[i].self_ns);
            if (sections_[i].kind == SectionKind::swap)
                done.swap_ns += done.sections[i].self_ns;
            else if (sections_[i].kind == SectionKind::wait)
                done.wait_ns += done.sections[i].self_ns;
        }
        frames_.push_back(std::move(done));
    }
    begin_frame(counted_ns_);
}

const ProfiledFrame *FrameProfile::frame(std::uint64_t number) const {
    const auto at = std::ranges::lower_bound(frames_, number, {}, &ProfiledFrame::number);
    return at != frames_.end() && at->number == number ? &*at : nullptr;
}

void FrameProfile::set_gpu_times(std::uint64_t number, std::span<const std::uint64_t> pass_ns) {
    const auto at = std::ranges::lower_bound(frames_, number, {}, &ProfiledFrame::number);
    if (at != frames_.end() && at->number == number && pass_ns.size() == gpu_passes_.size())
        at->gpu_ns.assign(pass_ns.begin(), pass_ns.end());
}

void FrameProfile::clear() { frames_.clear(); }

std::vector<const ProfiledFrame *> frames_within(const FrameProfile &profile, std::uint64_t window_ns) {
    std::vector<const ProfiledFrame *> kept;
    std::uint64_t covered_ns = 0;
    for (auto frame = profile.frames().rbegin(); frame != profile.frames().rend() && covered_ns < window_ns; ++frame) {
        kept.push_back(&*frame);
        covered_ns += frame->total_ns;
    }
    std::ranges::reverse(kept);
    return kept;
}

ProfileSummary profile_summary(std::span<const ProfiledFrame *const> frames) {
    ProfileSummary out;
    out.frames = frames.size();
    if (frames.empty())
        return out;
    std::vector<double> totals, works;
    std::size_t gpu_frames = 0;
    for (const ProfiledFrame *frame : frames) {
        totals.push_back(ms(frame->total_ns));
        works.push_back(ms(frame->work_ns()));
        out.swap_average_ms += ms(frame->swap_ns);
        out.wait_average_ms += ms(frame->wait_ns);
        if (frame->gpu_ns.empty())
            continue;
        ++gpu_frames;
        out.gpu_pass_average_ms.resize(frame->gpu_ns.size());
        for (std::size_t pass = 0; pass < frame->gpu_ns.size(); ++pass)
            out.gpu_pass_average_ms[pass] += ms(frame->gpu_ns[pass]);
    }
    std::ranges::sort(totals);
    std::ranges::sort(works);
    const auto count = static_cast<double>(frames.size());
    out.frame_average_ms = average(totals);
    out.per_second = out.frame_average_ms > 0 ? 1000 / out.frame_average_ms : 0;
    out.frame_median_ms = percentile(totals, 0.5);
    out.frame_p99_ms = percentile(totals, 0.99);
    out.frame_most_ms = totals.back();
    out.work_average_ms = average(works);
    out.work_median_ms = percentile(works, 0.5);
    out.work_p99_ms = percentile(works, 0.99);
    out.work_most_ms = works.back();
    out.swap_average_ms /= count;
    out.wait_average_ms /= count;
    for (double &pass : out.gpu_pass_average_ms)
        out.gpu_average_ms += pass /= static_cast<double>(gpu_frames);
    return out;
}

std::vector<SectionSummary> section_summaries(const FrameProfile &profile,
                                              std::span<const ProfiledFrame *const> frames) {
    std::vector<SectionSummary> all(profile.sections().size());
    double work_ms = 0;
    for (const ProfiledFrame *frame : frames) {
        work_ms += ms(frame->work_ns());
        for (std::size_t i = 0; i < frame->sections.size(); ++i) {
            const SectionTime &time = frame->sections[i];
            all[i].self_ms += ms(time.self_ns);
            all[i].inclusive_ms += ms(time.inclusive_ns);
            all[i].calls += time.calls;
            all[i].self_most_ms = std::max(all[i].self_most_ms, ms(time.self_ns));
        }
    }
    for (std::size_t i = 0; i < all.size(); ++i) {
        const SectionKind kind = profile.sections()[i].kind;
        const bool is_work = kind != SectionKind::swap && kind != SectionKind::wait;
        all[i].section = i;
        all[i].work_share = is_work && work_ms > 0 ? all[i].self_ms / work_ms : 0;
        for (double *sum : {&all[i].self_ms, &all[i].inclusive_ms, &all[i].calls})
            *sum /= static_cast<double>(std::max<std::size_t>(frames.size(), 1));
    }
    std::erase_if(all, [](const SectionSummary &one) { return one.calls == 0 && one.self_ms == 0; });
    std::ranges::stable_sort(all, std::ranges::greater{}, &SectionSummary::self_ms);
    return all;
}

double spike_threshold_ms(const ProfileSummary &summary, double wanted_ms) {
    return wanted_ms > 0 ? wanted_ms : 2 * summary.work_median_ms + 2;
}

std::string profile_csv(const FrameProfile &profile, std::uint64_t first, std::uint64_t last) {
    std::string out;
    const auto &frames = profile.frames();
    for (auto frame = std::ranges::lower_bound(frames, first, {}, &ProfiledFrame::number);
         frame != frames.end() && frame->number <= last; ++frame)
        append_frame(out, profile, *frame);
    return out;
}

} // namespace verdite
