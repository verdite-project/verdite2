#ifndef KF_AUDIO_REVERB_H
#define KF_AUDIO_REVERB_H

// The reverb every wet voice is sent to: the console's own network, or a
// denser one sized from the same room.

#include <kf/audio/frame.h>
#include <kf/platform/types.h>

#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace kf {
// The rooms the game asks for, as the sound library names them: GAME sounds in
// studio C (large), OPEN in the hall.
enum class ReverbPreset : u8 { studio_large, hall };

enum class ReverbMode : u8 {
    hardware, // the console's, with the filters it resamples through
    enhanced, // a feedback delay network as large, long and dark as the room
    legacy    // the console's network without its filters, as main's "Original" has it
};

// A room as the sound processor's registers describe it. Offsets are in units
// of 8 bytes of its memory (four samples at 22050 Hz), gains in 32768ths.
struct ReverbRoom {
    u32 work_bytes; // its buffer's size
    u16 d_apf1, d_apf2;
    s16 v_iir, v_comb1, v_comb2, v_comb3, v_comb4, v_wall, v_apf1, v_apf2;
    u16 m_lsame, m_rsame, m_lcomb1, m_rcomb1, m_lcomb2, m_rcomb2, d_lsame, d_rsame;
    u16 m_ldiff, m_rdiff, m_lcomb3, m_rcomb3, m_lcomb4, m_rcomb4, d_ldiff, d_rdiff;
    u16 m_lapf1, m_rapf1, m_lapf2, m_rapf2;
    s16 v_lin, v_rin;
};
const ReverbRoom &reverb_room(ReverbPreset preset);

// The console's network at 22050 Hz, in its whole-number arithmetic.
class HardwareReverb {
public:
    enum class Resampling : u8 {
        half_band, // in and out through the console's 39-tap filter
        hold       // every other sample in, each sample out twice: aliased and grainy
    };
    explicit HardwareReverb(Resampling resampling) : resampling_(resampling) {}

    // Takes the room and forgets the last one's tail.
    void set_room(const ReverbRoom &room);
    StereoFrame process(StereoFrame send);

private:
    struct Sample {
        s32 left = 0;
        s32 right = 0;
    };
    static constexpr std::size_t down_length = 64, up_length = 32;
    // Each stored twice, a length apart, so a filter's window never wraps.
    template <std::size_t length> using DoubledRing = std::array<s16, length * 2>;

    Sample step(Sample input);
    Sample process_half_band(Sample send);
    Sample process_hold(Sample send);
    [[nodiscard]] s32 read(int offset, int samples_back = 0) const;
    void write(int offset, s32 sample);

    Resampling resampling_;
    ReverbRoom room_{};
    std::vector<s16> work_;
    std::size_t cursor_ = 0;
    unsigned tick_ = 0;
    Sample held_;
    DoubledRing<down_length> down_left_{}, down_right_{};
    DoubledRing<up_length> up_left_{}, up_right_{};
};

// Eight delay lines feeding each other at 44100 Hz. A change of room fades the
// old one out and the new one in.
class EnhancedReverb {
public:
    void set_room(const ReverbRoom &room);
    // Silent until the next set_room, which starts at once, with no fade.
    void stop() { started_ = false; }
    StereoFrame process(StereoFrame send);

    static constexpr std::size_t line_count = 8;
    // What a room comes to, in the network's terms.
    struct Tank {
        std::array<int, line_count> line_frames{};
        std::array<float, line_count> line_gains{};
        float damping = 0;
        int pre_delay_frames = 0;
        StereoFrame input; // the gain each side's send comes in at
    };
    static Tank tank_for(const ReverbRoom &room);

private:
    static constexpr std::size_t diffuser_count = 4;
    static constexpr std::size_t pre_delay_length = 8192;
    static constexpr std::size_t line_length = 11040; // a quarter second and the modulation
    static constexpr std::size_t diffuser_length = 402;
    struct Line {
        std::array<float, line_length> frames{};
        int position = 0;
        float damped = 0;
        [[nodiscard]] float read(float delay_frames) const;
        void write(float sample);
    };
    struct Diffuser {
        std::array<float, diffuser_length> frames{};
        int position = 0;
        float process(float sample, int length);
    };

    void start(const Tank &tank);
    void advance_fade();
    StereoFrame diffused(StereoFrame send);

    Tank tank_, next_;
    bool started_ = false, changing_ = false;
    float fade_ = 1;
    float slow_phase_ = 0, fast_phase_ = 0;
    std::array<Line, line_count> lines_;
    std::array<std::array<Diffuser, diffuser_count>, 2> diffusers_;
    std::array<StereoFrame, pre_delay_length> pre_delay_{};
    std::size_t pre_position_ = 0;
};

// The reverb the mixer plays through, in whichever mode is chosen.
class Reverb {
public:
    Reverb();
    // Changing the mode or the room starts from silence, except that the
    // enhanced reverb fades between rooms. The same again changes nothing.
    void set_mode(ReverbMode mode);
    void set_preset(ReverbPreset preset);
    [[nodiscard]] ReverbPreset preset() const { return preset_; }
    // The same room, silent: no tail.
    void clear();
    // One frame at the mixer's rate: what the wet voices sent, for its return.
    StereoFrame process(StereoFrame send);

private:
    void apply_room();

    ReverbMode mode_ = ReverbMode::enhanced;
    ReverbPreset preset_ = ReverbPreset::studio_large;
    HardwareReverb hardware_{HardwareReverb::Resampling::half_band};
    HardwareReverb legacy_{HardwareReverb::Resampling::hold};
    EnhancedReverb enhanced_;
};
}

#endif // KF_AUDIO_REVERB_H
