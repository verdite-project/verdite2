#include <kf/platform/pad_rumble.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <utility>

namespace kf {
namespace {
constexpr std::uint64_t between_waves_ms = 15; // a changed wave waits this long
constexpr std::uint64_t renew_ms = 30;         // a standing one is sent again
constexpr Uint32 motors_run_ms = 120;          // unless renewed

class Motors final : public RumbleOutput {
public:
    explicit Motors(SDL_Gamepad *pad) : pad_(pad) {}
    // A pad without motors refuses; that is not worth trying anything else for.
    bool play(const RumbleWave &wave) override {
        SDL_RumbleGamepad(pad_, strength(wave.low), strength(wave.high), motors_run_ms);
        return true;
    }
    void stop() override { SDL_RumbleGamepad(pad_, 0, 0, 0); }

private:
    static Uint16 strength(float of_one) {
        return static_cast<Uint16>(std::lround(std::clamp(of_one, 0.0f, 1.0f) * 65535.0f));
    }
    SDL_Gamepad *pad_; // borrowed
};

struct HidCloser {
    void operator()(SDL_hid_device *device) const { SDL_hid_close(device); }
};

// Written beside SDL, which reads the pad through a handle of its own.
class SwitchActuators final : public RumbleOutput {
public:
    explicit SwitchActuators(SDL_hid_device *device) : device_(device) {}
    ~SwitchActuators() override { write(std::nullopt); }
    SwitchActuators(const SwitchActuators &) = delete;
    SwitchActuators &operator=(const SwitchActuators &) = delete;
    bool play(const RumbleWave &wave) override { return write(wave); }
    void stop() override { write(std::nullopt); }

private:
    bool write(const std::optional<RumbleWave> &wave) {
        const SwitchRumbleReport report = switch_rumble_report(wave, count_++);
        return SDL_hid_write(device_.get(), report.data(), report.size()) >= 0;
    }
    std::unique_ptr<SDL_hid_device, HidCloser> device_;
    u8 count_ = 0;
};

struct StreamCloser {
    void operator()(SDL_AudioStream *stream) const { SDL_DestroyAudioStream(stream); }
};

class DualSenseActuators final : public RumbleOutput {
public:
    // Null when the pad's sound card is not there, as over Bluetooth, or has not
    // its four channels: fewer would be heard, not felt.
    static std::unique_ptr<DualSenseActuators> open();
    bool play(const RumbleWave &wave) override { return set(wave); }
    void stop() override { set(std::nullopt); }

private:
    DualSenseActuators() = default;
    bool set(const std::optional<RumbleWave> &wave) {
        if (!SDL_LockAudioStream(stream_.get()))
            return false;
        sound_.set(wave);
        SDL_UnlockAudioStream(stream_.get());
        return SDL_GetAudioStreamDevice(stream_.get()) != 0; // 0: unplugged
    }
    // On SDL's audio thread, with the stream locked.
    static void SDLCALL feed(void *self, SDL_AudioStream *stream, int wanted_bytes, int) {
        std::array<float, static_cast<std::size_t>(HapticSound::channels) * 256> block{};
        for (int left = wanted_bytes; left > 0; left -= static_cast<int>(sizeof block)) {
            static_cast<DualSenseActuators *>(self)->sound_.fill(block);
            if (!SDL_PutAudioStreamData(stream, block.data(), static_cast<int>(sizeof block)))
                return;
        }
    }
    HapticSound sound_;                                     // behind the stream's lock
    std::unique_ptr<SDL_AudioStream, StreamCloser> stream_; // closed first: feed uses sound_
};

SDL_AudioDeviceID dualsense_sound_card() {
    int count = 0;
    SDL_AudioDeviceID *devices = SDL_GetAudioPlaybackDevices(&count);
    SDL_AudioDeviceID found = 0;
    for (int i = 0; devices && i < count && found == 0; ++i) {
        const char *name = SDL_GetAudioDeviceName(devices[i]);
        if (name && (SDL_strcasestr(name, "DualSense") || SDL_strcasestr(name, "Wireless Controller")))
            found = devices[i];
    }
    SDL_free(devices);
    return found;
}

std::unique_ptr<DualSenseActuators> DualSenseActuators::open() {
    const SDL_AudioDeviceID card = dualsense_sound_card();
    SDL_AudioSpec has{};
    if (card == 0 || !SDL_GetAudioDeviceFormat(card, &has, nullptr))
        return nullptr;
    if (has.channels != HapticSound::channels) {
        std::fprintf(stderr, "kf2: rumble: the DualSense's sound card has %d channels, not 4; its motors are used\n",
                     has.channels);
        return nullptr;
    }
    std::unique_ptr<DualSenseActuators> actuators(new DualSenseActuators); // the constructor is private
    const SDL_AudioSpec spec{SDL_AUDIO_F32, HapticSound::channels, HapticSound::sample_rate};
    // Named apart from the game's sound, so that a mixer's mute for that one is not taken for this.
    SDL_SetHint(SDL_HINT_APP_NAME, "Verdite2 haptics");
    SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_NAME, "Haptics");
    actuators->stream_.reset(SDL_OpenAudioDeviceStream(card, &spec, feed, actuators.get()));
    SDL_ResetHint(SDL_HINT_APP_NAME);
    SDL_ResetHint(SDL_HINT_AUDIO_DEVICE_STREAM_NAME);
    if (!actuators->stream_ || !SDL_ResumeAudioStreamDevice(actuators->stream_.get())) {
        std::fprintf(stderr, "kf2: rumble: the DualSense's actuators: %s\n", SDL_GetError());
        return nullptr;
    }
    return actuators;
}

std::unique_ptr<RumbleOutput> open_switch_actuators(SDL_Gamepad *pad) {
    // A pad read some other way than through its HID device has no path that opens.
    const char *path = SDL_GetGamepadPath(pad);
    if (!path || SDL_hid_init() != 0)
        return nullptr;
    SDL_hid_device *device = SDL_hid_open_path(path);
    if (!device) {
        std::fprintf(stderr, "kf2: rumble: HD rumble: %s\n", SDL_GetError());
        return nullptr;
    }
    return std::make_unique<SwitchActuators>(device);
}

// Null when the pad has none of the finer ways.
std::unique_ptr<RumbleOutput> open_actuators(SDL_Gamepad *pad) {
    switch (SDL_GetGamepadType(pad)) {
    case SDL_GAMEPAD_TYPE_PS5:
        return DualSenseActuators::open();
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        return open_switch_actuators(pad);
    default:
        return nullptr;
    }
}
} // namespace

void PadRumble::use(SDL_Gamepad *pad, RumbleDetail detail) {
    if (pad == pad_ && detail == detail_)
        return;
    if (output_ && sent_)
        output_->stop();
    output_.reset();
    sent_.reset();
    pad_ = pad;
    detail_ = detail;
    if (pad_ && detail_ == RumbleDetail::full)
        output_ = open_actuators(pad_); // now: a sound card takes 20 ms, a frame of the first draw
}

void PadRumble::play(const std::optional<RumbleWave> &wave, std::uint64_t now_ms) {
    if (!pad_)
        return;
    if (!wave) { // left alone while nothing is asked
        if (std::exchange(sent_, std::nullopt))
            output_->stop();
        return;
    }
    if (sent_ && now_ms - sent_ms_ < (wave == sent_ ? renew_ms : between_waves_ms))
        return;
    if (!output_ && detail_ == RumbleDetail::full) // the pad's sound card may have come after the pad
        output_ = open_actuators(pad_);
    if (!output_)
        output_ = std::make_unique<Motors>(pad_);
    if (!output_->play(*wave)) {
        std::fprintf(stderr, "kf2: rumble: the pad's actuators stopped answering; its motors are used\n");
        output_ = std::make_unique<Motors>(pad_);
        (void)output_->play(*wave); // motors do not refuse
    }
    sent_ = wave;
    sent_ms_ = now_ms;
}
} // namespace kf
