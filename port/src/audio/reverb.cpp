#include <kf/audio/reverb.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <numbers>

namespace kf {
namespace {
constexpr float pcm16_scale = 32768.0f;
constexpr double gain_unity = 32768.0;
constexpr int samples_per_offset = 4;       // a room's offsets, in the 22050 Hz buffer
constexpr int frames_per_offset = 8;        // and at the mixer's rate
constexpr double network_rate_hz = 22050.0; // half the mixer's
constexpr float tau = 2 * std::numbers::pi_v<float>;

constexpr s16 gain(unsigned bits) { return static_cast<s16>(static_cast<u16>(bits)); }

// The sound library's own settings, as GAME.EXE carries them.
constexpr ReverbRoom studio_large = {
    0x6fe0,
    0x00e3, 0x00a9,
    0x6f60, 0x4fa8, gain(0xbce0), 0x4510, gain(0xbef0), gain(0xa680), 0x5680, 0x52c0,
    0x0dfb, 0x0b58, 0x0d09, 0x0a3c, 0x0bd9, 0x0973, 0x0b59, 0x08da,
    0x08d9, 0x05e9, 0x07ec, 0x04b0, 0x06ef, 0x03d2, 0x05ea, 0x031d,
    0x031c, 0x0238, 0x0154, 0x00aa,
    gain(0x8000), gain(0x8000)};
constexpr ReverbRoom hall = {
    0xade0,
    0x01a5, 0x0139,
    0x6000, 0x5000, 0x4c00, gain(0xb800), gain(0xbc00), gain(0xc000), 0x6000, 0x5c00,
    0x15ba, 0x11bb, 0x14c2, 0x10bd, 0x11bc, 0x0dc1, 0x11c0, 0x0dc3,
    0x0dc0, 0x09c1, 0x0bc4, 0x07c1, 0x0a00, 0x06cd, 0x09c2, 0x05c1,
    0x05c0, 0x041a, 0x0274, 0x013a,
    gain(0x8000), gain(0x8000)};

s32 clip16(s32 sample) { return std::clamp<s32>(sample, INT16_MIN, INT16_MAX); }
s32 scaled(s32 sample, s16 by) { return (sample * by) >> 15; }

// The non-zero taps of the console's 39-tap half-band filter (psx-spx, "Reverb
// Buffer Resampling"), without its centre, 0x4000.
constexpr std::array<s32, 20> half_band = {-0x0001, 0x0002, -0x000a, 0x0023, -0x0067, 0x010a, -0x0268,
                                           0x0534, -0x0b90, 0x2806, 0x2806, -0x0b90, 0x0534, -0x0268,
                                           0x010a, -0x0067, 0x0023, -0x000a, 0x0002, -0x0001};
constexpr s32 half_band_center = 0x4000;
constexpr unsigned half_band_span = 38; // from its first tap to its last
constexpr std::size_t center_tap = 19;

s32 downsampled(std::span<const s16> window) {
    s32 sum = half_band_center * window[center_tap];
    for (std::size_t tap = 0; tap < half_band.size(); ++tap)
        sum += half_band[tap] * window[tap * 2];
    return clip16(sum >> 15);
}

s32 upsampled(std::span<const s16> window) {
    s32 sum = 0;
    for (std::size_t tap = 0; tap < half_band.size(); ++tap)
        sum += half_band[tap] * window[tap];
    return clip16(sum >> 14);
}
} // namespace

const ReverbRoom &reverb_room(ReverbPreset preset) { return preset == ReverbPreset::hall ? hall : studio_large; }

// ---- The console's network ----

void HardwareReverb::set_room(const ReverbRoom &room) {
    room_ = room;
    work_.assign(room.work_bytes / sizeof(s16), 0);
    cursor_ = 0;
    tick_ = 0;
    held_ = {};
    down_left_ = down_right_ = {};
    up_left_ = up_right_ = {};
}

s32 HardwareReverb::read(int offset, int samples_back) const {
    const int length = static_cast<int>(work_.size());
    const int at = (static_cast<int>(cursor_) + offset * samples_per_offset - samples_back) % length;
    return work_[static_cast<std::size_t>(at < 0 ? at + length : at)];
}

void HardwareReverb::write(int offset, s32 sample) {
    work_[(cursor_ + static_cast<std::size_t>(offset) * samples_per_offset) % work_.size()] =
        static_cast<s16>(clip16(sample));
}

// psx-spx, "SPU Reverb Formula".
HardwareReverb::Sample HardwareReverb::step(Sample input) {
    const ReverbRoom &r = room_;
    const s32 in_left = scaled(input.left, r.v_lin), in_right = scaled(input.right, r.v_rin);
    const auto reflect = [&](s32 in, u16 from, u16 to) {
        const s32 last = read(to, 1);
        write(to, scaled(in + scaled(read(from), r.v_wall) - last, r.v_iir) + last);
    };
    reflect(in_left, r.d_lsame, r.m_lsame);
    reflect(in_right, r.d_rsame, r.m_rsame);
    reflect(in_left, r.d_rdiff, r.m_ldiff);
    reflect(in_right, r.d_ldiff, r.m_rdiff);

    const auto comb = [&](u16 first, u16 second, u16 third, u16 fourth) {
        return scaled(read(first), r.v_comb1) + scaled(read(second), r.v_comb2) + scaled(read(third), r.v_comb3) +
               scaled(read(fourth), r.v_comb4);
    };
    const auto all_pass = [&](s32 sample, u16 to, u16 delay, s16 by) {
        const s32 delayed = read(to, delay * samples_per_offset);
        sample -= scaled(delayed, by);
        write(to, sample);
        return scaled(sample, by) + delayed;
    };
    s32 left = comb(r.m_lcomb1, r.m_lcomb2, r.m_lcomb3, r.m_lcomb4);
    s32 right = comb(r.m_rcomb1, r.m_rcomb2, r.m_rcomb3, r.m_rcomb4);
    left = all_pass(left, r.m_lapf1, r.d_apf1, r.v_apf1);
    right = all_pass(right, r.m_rapf1, r.d_apf1, r.v_apf1);
    left = all_pass(left, r.m_lapf2, r.d_apf2, r.v_apf2);
    right = all_pass(right, r.m_rapf2, r.d_apf2, r.v_apf2);

    cursor_ = (cursor_ + 1) % work_.size();
    return {clip16(left), clip16(right)};
}

HardwareReverb::Sample HardwareReverb::process_hold(Sample send) {
    tick_ ^= 1;
    if (tick_ != 0)
        held_ = step(send);
    return held_;
}

HardwareReverb::Sample HardwareReverb::process_half_band(Sample send) {
    const unsigned at = tick_;
    tick_ = (tick_ + 1) % down_length;
    down_left_[at] = down_left_[at + down_length] = static_cast<s16>(send.left);
    down_right_[at] = down_right_[at + down_length] = static_cast<s16>(send.right);

    const unsigned up_at = at / 2;
    const unsigned up_window = (up_at - center_tap) % up_length;
    if (at % 2 == 0) {
        // Between the network's samples every tap but the centre meets a zero.
        const std::size_t center = up_window + (center_tap - 1) / 2;
        return {up_left_[center], up_right_[center]};
    }
    const unsigned down_window = (at - half_band_span) % down_length;
    const Sample out = step({downsampled(std::span(down_left_).subspan(down_window)),
                             downsampled(std::span(down_right_).subspan(down_window))});
    up_left_[up_at] = up_left_[up_at + up_length] = static_cast<s16>(out.left);
    up_right_[up_at] = up_right_[up_at + up_length] = static_cast<s16>(out.right);
    return {upsampled(std::span(up_left_).subspan(up_window)), upsampled(std::span(up_right_).subspan(up_window))};
}

StereoFrame HardwareReverb::process(StereoFrame send) {
    const Sample in{clip16(static_cast<s32>(std::lrint(send.left * pcm16_scale))),
                    clip16(static_cast<s32>(std::lrint(send.right * pcm16_scale)))};
    const Sample out = resampling_ == Resampling::half_band ? process_half_band(in) : process_hold(in);
    return {static_cast<float>(out.left) / pcm16_scale, static_cast<float>(out.right) / pcm16_scale};
}

// ---- The enhanced network ----

namespace {
constexpr std::array<double, EnhancedReverb::line_count> line_spread = {0.4471, 0.5143, 0.5821, 0.6563,
                                                                        0.7331, 0.8127, 0.8941, 1.0};
constexpr std::array<std::array<int, 4>, 2> diffuser_frames = {{{142, 107, 379, 277}, {165, 130, 402, 300}}};
constexpr float diffusion = 0.6f;
constexpr int modulation_frames = 12;
constexpr std::size_t slow_line = 0, fast_line = 5; // the two whose length sways, against ringing
constexpr float slow_sway_hz = 0.31f, fast_sway_hz = 0.47f;
constexpr float fade_frames = 1102; // 25 ms
constexpr float quietest = 1e-12f;  // below this a decaying value is zero, not a slow denormal
// As loud as the console's network in the same room (main, docs/AUDIO.md).
constexpr float output_gain = 0.48f;

// The room's reflection loop, once round, in seconds.
double loop_seconds(const ReverbRoom &room) {
    double offsets = 0;
    int loops = 0;
    for (const auto &[to, from] : {std::pair{room.m_lsame, room.d_lsame}, {room.m_ldiff, room.d_rdiff}})
        if (to > from) {
            offsets += to - from;
            ++loops;
        }
    return loops ? offsets / loops * frames_per_offset / mixer_rate_hz : 0;
}

// Frames from a reflection to the earliest comb tap that hears it.
int first_echo_frames(const ReverbRoom &room) {
    struct Tap {
        u16 reflection, comb;
        s16 gain;
    };
    int first = std::numeric_limits<int>::max();
    for (const auto &[reflection, comb, by] :
         {Tap{room.m_lsame, room.m_lcomb1, room.v_comb1}, Tap{room.m_lsame, room.m_lcomb2, room.v_comb2},
          Tap{room.m_ldiff, room.m_lcomb3, room.v_comb3}, Tap{room.m_ldiff, room.m_lcomb4, room.v_comb4}})
        if (by != 0 && comb != 0 && reflection > comb)
            first = std::min(first, (reflection - comb) * frames_per_offset);
    return first == std::numeric_limits<int>::max() ? 0 : first;
}
} // namespace

EnhancedReverb::Tank EnhancedReverb::tank_for(const ReverbRoom &room) {
    const double loop = loop_seconds(room);
    // Each time round, the loop is turned down by v_wall and passes v_iir's one-pole low-pass.
    const double wall = std::abs(room.v_wall / gain_unity);
    constexpr double shortest_s = 0.3, longest_s = 6.0;
    const double decay_s = wall < 0.01 ? shortest_s
                                       : std::clamp(loop * 3 / -std::log10(std::min(wall, 0.999)), shortest_s, longest_s);
    const double follow = std::clamp(room.v_iir / gain_unity, 0.01, 0.99);
    const double cutoff_hz =
        std::clamp(-std::log(1 - follow) * network_rate_hz / (2 * std::numbers::pi), 1000.0, 16000.0);

    Tank tank;
    tank.input = {static_cast<float>(room.v_lin / gain_unity), static_cast<float>(room.v_rin / gain_unity)};
    const double size_s = std::clamp(loop, 0.03, 0.25);
    for (std::size_t line = 0; line < line_count; ++line) {
        const int frames = std::max(64, static_cast<int>(std::lrint(size_s * line_spread[line] * mixer_rate_hz)));
        tank.line_frames[line] = frames;
        tank.line_gains[line] = static_cast<float>(std::pow(10.0, -3.0 * frames / mixer_rate_hz / decay_s));
    }
    tank.damping = static_cast<float>(std::exp(-2 * std::numbers::pi * cutoff_hz / mixer_rate_hz));
    tank.pre_delay_frames =
        std::clamp(first_echo_frames(room) - tank.line_frames.front(), 0, static_cast<int>(pre_delay_length) - 1);
    return tank;
}

float EnhancedReverb::Line::read(float delay_frames) const {
    float at = static_cast<float>(position) - delay_frames;
    if (at < 0)
        at += static_cast<float>(line_length);
    const auto whole = std::min(static_cast<std::size_t>(at), line_length - 1);
    const float older = frames[whole], newer = frames[(whole + 1) % line_length];
    return older + (newer - older) * (at - static_cast<float>(whole));
}

void EnhancedReverb::Line::write(float sample) {
    frames[static_cast<std::size_t>(position)] = sample;
    position = (position + 1) % static_cast<int>(line_length);
}

float EnhancedReverb::Diffuser::process(float sample, int length) {
    const float delayed = frames[static_cast<std::size_t>(position)];
    const float kept = sample + diffusion * delayed;
    frames[static_cast<std::size_t>(position)] = kept;
    position = (position + 1) % length;
    return delayed - diffusion * kept;
}

void EnhancedReverb::start(const Tank &tank) {
    tank_ = tank;
    started_ = true;
    changing_ = false;
    for (Line &line : lines_) {
        line.frames.fill(0);
        line.damped = 0;
    }
    for (auto &side : diffusers_)
        for (Diffuser &diffuser : side) {
            diffuser.frames.fill(0);
            diffuser.position = 0;
        }
    pre_delay_.fill({});
}

void EnhancedReverb::set_room(const ReverbRoom &room) {
    next_ = tank_for(room);
    if (started_) {
        changing_ = true;
        return;
    }
    start(next_);
    fade_ = 1;
}

void EnhancedReverb::advance_fade() {
    if (!changing_) {
        fade_ = std::min(1.0f, fade_ + 1 / fade_frames);
        return;
    }
    fade_ -= 1 / fade_frames;
    if (fade_ <= 0) {
        start(next_);
        fade_ = 0;
    }
}

StereoFrame EnhancedReverb::diffused(StereoFrame send) {
    pre_delay_[pre_position_] = {send.left * tank_.input.left, send.right * tank_.input.right};
    StereoFrame frame =
        pre_delay_[(pre_position_ + pre_delay_length - static_cast<std::size_t>(tank_.pre_delay_frames)) %
                   pre_delay_length];
    pre_position_ = (pre_position_ + 1) % pre_delay_length;
    for (std::size_t i = 0; i < diffuser_count; ++i) {
        frame.left = diffusers_[0][i].process(frame.left, diffuser_frames[0][i]);
        frame.right = diffusers_[1][i].process(frame.right, diffuser_frames[1][i]);
    }
    return frame;
}

StereoFrame EnhancedReverb::process(StereoFrame send) {
    if (!started_)
        return {};
    advance_fade();
    const StereoFrame input = diffused(send);

    slow_phase_ = std::fmod(slow_phase_ + tau * slow_sway_hz / mixer_rate_hz, tau);
    fast_phase_ = std::fmod(fast_phase_ + tau * fast_sway_hz / mixer_rate_hz, tau);

    float sum = 0;
    for (std::size_t i = 0; i < line_count; ++i) {
        float delay = static_cast<float>(tank_.line_frames[i]);
        if (i == slow_line)
            delay += modulation_frames * std::sin(slow_phase_);
        else if (i == fast_line)
            delay += modulation_frames * std::sin(fast_phase_);
        float &damped = lines_[i].damped;
        damped += (1 - tank_.damping) * (lines_[i].read(delay) - damped);
        if (std::abs(damped) < quietest)
            damped = 0;
        sum += damped;
    }
    // A Householder mix: every line into every other, with nothing gained or lost.
    sum *= 2.0f / line_count;
    for (std::size_t i = 0; i < line_count; ++i)
        lines_[i].write(tank_.line_gains[i] * (lines_[i].damped - sum) + (i % 2 == 0 ? input.left : input.right));

    const auto side = [&](std::size_t first) {
        return lines_[first].damped - lines_[first + 2].damped + lines_[first + 4].damped - lines_[first + 6].damped;
    };
    const float by = output_gain * fade_;
    return {std::clamp(side(0) * by, -1.0f, 1.0f), std::clamp(side(1) * by, -1.0f, 1.0f)};
}

// ---- The one in use ----

Reverb::Reverb() { apply_room(); }

void Reverb::set_mode(ReverbMode mode) {
    if (mode == mode_)
        return;
    mode_ = mode;
    enhanced_.stop(); // no tail from when it last played
    apply_room();
}

void Reverb::set_preset(ReverbPreset preset) {
    if (preset == preset_)
        return;
    preset_ = preset;
    apply_room();
}

void Reverb::clear() {
    enhanced_.stop();
    apply_room();
}

void Reverb::apply_room() {
    const ReverbRoom &room = reverb_room(preset_);
    switch (mode_) {
    case ReverbMode::hardware: hardware_.set_room(room); break;
    case ReverbMode::enhanced: enhanced_.set_room(room); break;
    case ReverbMode::legacy: legacy_.set_room(room); break;
    }
}

StereoFrame Reverb::process(StereoFrame send) {
    switch (mode_) {
    case ReverbMode::hardware: return hardware_.process(send);
    case ReverbMode::enhanced: return enhanced_.process(send);
    case ReverbMode::legacy: return legacy_.process(send);
    }
    return {};
}
} // namespace kf
