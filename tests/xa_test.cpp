// Unit tests for the XA ADPCM decoder (port/include/kf/audio/xa.h).
#include <kf/audio/xa.h>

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

using Sector = std::array<u8, xa_raw_sector_bytes>;

// An XA audio sector of the given file and channel; coding 0x01 is stereo at 37800 Hz.
Sector audio_sector(u8 file, u8 channel, u8 coding) {
    Sector sector{};
    sector[16] = file;
    sector[17] = channel;
    sector[18] = 0x24; // audio, form 2
    sector[19] = coding;
    return sector;
}

// Sets unit's parameter in group 0 and its sample n's nibble.
void set_sample(Sector &sector, std::size_t unit, u8 parameter, std::size_t n, u8 nibble) {
    u8 *group = sector.data() + 24;
    group[4 + unit] = parameter;
    group[16 + n * 4 + unit / 2] |= static_cast<u8>(nibble << ((unit & 1) * 4));
}

void decodes_stereo_samples() {
    Sector sector = audio_sector(1, 0, 0x01);
    set_sample(sector, 0, 0x0c, 0, 0x1); // left: shift 12, +1
    set_sample(sector, 1, 0x00, 0, 0xf); // right: shift 0, -1 << 12
    XaDecoder decoder;
    const auto sound = decoder.decode(sector);
    expect(sound.has_value(), "an XA audio sector decodes");
    if (!sound)
        return;
    expect(sound->channels == 2 && sound->rate_hz == 37800, "stereo at 37800 Hz");
    expect(sound->samples.size() == 18 * 4 * 28 * 2, "a stereo sector holds 4032 samples");
    expect(sound->samples[0] == 1 && sound->samples[1] == -4096, "units 0 and 1 are left and right");
}

void filters_use_the_previous_samples() {
    Sector sector = audio_sector(1, 0, 0x00); // mono
    set_sample(sector, 0, 0x08, 0, 0x1);      // shift 8: 16
    set_sample(sector, 0, 0x18, 1, 0x0);      // filter 1: 16 * 60 / 64 = 15
    XaDecoder decoder;
    const auto sound = decoder.decode(sector);
    expect(sound && sound->samples[0] == 16 && sound->samples[1] == 15, "filter 1 adds 60/64 of the previous sample");
}

void follows_one_channel() {
    XaDecoder decoder;
    expect(decoder.decode(audio_sector(1, 2, 0x01)).has_value(), "the first channel is followed");
    expect(!decoder.decode(audio_sector(1, 3, 0x01)).has_value(), "another channel is ignored");
    Sector data{};
    data[18] = 0x08; // data, form 1
    expect(!decoder.decode(data).has_value(), "a data sector is not audio");
    expect(!decoder.decode(audio_sector(1, 2, 0x11)).has_value(), "8-bit audio is not decoded");
}
}

int main() {
    decodes_stereo_samples();
    filters_use_the_previous_samples();
    follows_one_channel();
    if (failures == 0)
        std::printf("xa_test: all passed\n");
    return failures == 0 ? 0 : 1;
}
