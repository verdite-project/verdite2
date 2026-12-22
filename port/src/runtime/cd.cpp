#include "machine_part.h"
#include "runtime.h"
#include "state_memory.h"

#include <kf/audio/sound.h>
#include <kf/audio/xa.h>
#include <kf/platform/console_clock.h>
#include <kf/psx/sdk.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <optional>
#include <vector>

// CD-ROM library calls served synchronously from the disc image. Reads finish
// before the call returns; completion callbacks are not interrupts here.

namespace kf::psx {
namespace {
constexpr u32 sector_bytes = 2048;
constexpr u32 pregap_sectors = 150;
constexpr u32 stream_header_bytes = 32;
constexpr u32 stream_payload_bytes = sector_bytes - stream_header_bytes;
constexpr u16 stream_magic = 0x0160;

struct CdState {
    u32 location;
    u32 mode;
    bool reading;
    bool streaming;
    std::array<u8, sector_bytes> sector;
    u32 sector_offset;
    void (*ready_callback)();
    void (*data_callback)();
    std::vector<u8> frame;
    std::array<u8, stream_header_bytes> frame_header;
    bool frame_locked;
    kf::XaDecoder xa;
    // When the stream's first sector arrived, and how many have arrived since.
    std::uint64_t stream_start_ns; // console clock
    u32 stream_sectors;
};
CdState cd;

u32 from_bcd(u8 value) { return (value >> 4) * 10 + (value & 15); }
u8 to_bcd(u32 value) { return static_cast<u8>((value / 10) << 4 | (value % 10)); }

u32 location_to_lba(const u_char *location) {
    const u32 absolute = (from_bcd(location[0]) * 60 + from_bcd(location[1])) * 75 + from_bcd(location[2]);
    return absolute >= pregap_sectors ? absolute - pregap_sectors : 0;
}

void lba_to_location(u32 lba, CdlLOC *location) {
    const u32 absolute = lba + pregap_sectors;
    location->minute = to_bcd(absolute / 75 / 60);
    location->second = to_bcd(absolute / 75 % 60);
    location->sector = to_bcd(absolute % 75);
    location->track = 0;
}

u16 le16(const u8 *bytes) { return static_cast<u16>(bytes[0] | (bytes[1] << 8)); }
u32 le32(const u8 *bytes) { return u32(le16(bytes)) | u32(le16(bytes + 2)) << 16; }

// A stream delivers sectors at the drive's speed; waits until the next one
// would have arrived, so the movies play at the disc's pace.
void wait_for_stream_sector() {
    constexpr std::uint64_t single_speed_sectors_per_second = 75;
    constexpr std::uint64_t ns_per_second = 1'000'000'000;
    // A stall longer than this is not made up afterwards.
    constexpr std::uint64_t catch_up_limit_ns = 250'000'000;
    const std::uint64_t rate = single_speed_sectors_per_second * ((cd.mode & CdlModeSpeed) ? 2 : 1);
    const std::uint64_t now = kf::console_clock_ns();
    std::uint64_t due = cd.stream_start_ns + std::uint64_t(cd.stream_sectors) * ns_per_second / rate;
    if (due + catch_up_limit_ns < now) {
        cd.stream_start_ns = now;
        cd.stream_sectors = 0;
        due = now;
    }
    kf::console_wait_until_ns(due);
    ++cd.stream_sectors;
}

// Reads the next sector of a stream into data. In real-time mode the drive
// sends XA audio sectors to the sound input instead of to memory.
bool read_stream_sector(u32 lba, std::array<u8, sector_bytes> &data) {
    wait_for_stream_sector();
    std::array<u8, disc_raw_sector_bytes> raw{};
    if (!disc_read_raw_sector(lba, raw))
        return disc_read_sector(lba, data.data());
    constexpr std::size_t form1_data_offset = 24;
    std::memcpy(data.data(), raw.data() + form1_data_offset, sector_bytes);
    if (cd.mode & CdlModeRT) {
        if (auto sound = cd.xa.decode(raw))
            sound_cd_queue(sound->samples, sound->channels, sound->rate_hz);
    }
    return true;
}
}

std::span<const u8> cd_stream_frame(const void *start) {
    const auto *begin = cd.frame.data();
    const auto *end = begin + cd.frame.size();
    const auto *at = static_cast<const u8 *>(start);
    if (!cd.frame_locked || at < begin || at >= end)
        return {};
    return {at, end};
}

bool cd_service_stream() {
    // Interrupt-driven reading delivers one data-ready event per sector.
    if (!cd.reading || !interrupt_enabled(event_class_cdrom, event_spec_cd_data_ready))
        return false;
    if (!disc_read_sector(cd.location, cd.sector.data())) {
        cd.reading = false;
        return false;
    }
    ++cd.location;
    cd.sector_offset = 0;
    interrupt_raise(event_class_cdrom, event_spec_cd_data_ready);
    return true;
}

void cd_stop_stream() {
    if (cd.streaming)
        kf::sound_cd_clear();
    cd.reading = cd.streaming = cd.frame_locked = false;
}

// The drive between two sectors. A movie's stream is not part of a state: none
// plays between updates.
namespace {
struct SavedDrive {
    u32 location, mode, sector_offset;
    u8 reading;
    std::array<u8, 3> unused;
    SavedAddress ready_callback, data_callback;
    std::array<u8, sector_bytes> sector;
};
static_assert(sizeof(SavedDrive) == 32 + sector_bytes);

std::string capture_drive(verdite::ByteWriter &out) {
    if (cd.streaming)
        return "a movie is playing";
    const auto ready = address_save(reinterpret_cast<const void *>(cd.ready_callback));
    const auto data = address_save(reinterpret_cast<const void *>(cd.data_callback));
    if (!ready || !data)
        return "the drive's callback has no name in a state";
    out.value(SavedDrive{cd.location, cd.mode, cd.sector_offset, cd.reading, {}, *ready, *data, cd.sector});
    return "";
}

std::function<void()> read_drive(verdite::ByteReader &in) {
    const auto saved = in.value<SavedDrive>();
    if (!saved || saved->sector_offset > sector_bytes || saved->ready_callback.kind == AddressKind::memory ||
        saved->data_callback.kind == AddressKind::memory)
        return nullptr;
    const auto ready = address_load(saved->ready_callback, 0), data = address_load(saved->data_callback, 0);
    if (!ready || !data)
        return nullptr;
    return [drive = *saved, ready = reinterpret_cast<void (*)()>(*ready), data = reinterpret_cast<void (*)()>(*data)] {
        cd_stop_stream();
        cd.location = drive.location;
        cd.mode = drive.mode;
        cd.reading = drive.reading != 0;
        cd.sector = drive.sector;
        cd.sector_offset = drive.sector_offset;
        cd.ready_callback = ready;
        cd.data_callback = data;
    };
}
}

const MachinePart drive_part = {"drive", capture_drive, read_drive};
}

using namespace kf::psx;

extern "C" {
void CdInit(void) {
    cd.location = 0;
    cd.reading = cd.streaming = false;
}

CdlFILE *CdSearchFile(CdlFILE *fp, char *name) {
    kf::u32 lba = 0, size = 0;
    if (!disc_find(name, &lba, &size))
        return nullptr;
    lba_to_location(lba, &fp->pos);
    fp->size = size;
    std::memset(fp->name, 0, sizeof fp->name);
    const char *base = std::strrchr(name, '\\');
    std::strncpy(fp->name, base ? base + 1 : name, sizeof fp->name - 1);
    return fp;
}

int CdControl(u_char com, u_char *param, u_char *result) {
    if (result)
        result[0] = cd.reading ? 0x22 : 0x02;
    switch (com) {
    case CdlSetloc:
        if (param)
            cd.location = location_to_lba(param);
        break;
    case CdlSeekL:
    case CdlSeekP:
        if (param)
            cd.location = location_to_lba(param);
        cd.reading = false;
        interrupt_raise(event_class_cdrom, event_spec_cd_complete);
        break;
    case CdlReadN:
    case CdlReadS:
        if (param)
            cd.location = location_to_lba(param);
        cd.reading = true;
        cd.sector_offset = sector_bytes;
        break;
    case CdlPause:
    case CdlStop:
    case CdlStandby:
        if (cd.streaming)
            kf::sound_cd_clear();
        cd.reading = cd.streaming = false;
        interrupt_raise(event_class_cdrom, event_spec_cd_complete);
        break;
    case CdlSetmode:
        if (param)
            cd.mode = param[0];
        break;
    default:
        break;
    }
    return 1;
}

int CdControlB(u_char com, u_char *param, u_char *result) {
    return CdControl(com, param, result);
}

int CdReady(int, u_char *result) {
    if (!cd.reading)
        return CdlDiskError;
    if (!disc_read_sector(cd.location, cd.sector.data())) {
        cd.reading = false;
        return CdlDiskError;
    }
    ++cd.location;
    cd.sector_offset = 0;
    if (result)
        result[0] = 0x22;
    return CdlDataReady;
}

int CdGetSector(void *madr, int size) {
    const kf::u32 bytes = static_cast<kf::u32>(size) * 4;
    if (cd.sector_offset + bytes > sector_bytes)
        return 0;
    std::memcpy(madr, cd.sector.data() + cd.sector_offset, bytes);
    cd.sector_offset += bytes;
    return 1;
}

int CdRead(int sectors, u_int *buf, int mode) {
    cd.mode = static_cast<kf::u32>(mode);
    auto *destination = reinterpret_cast<kf::u8 *>(buf);
    for (int i = 0; i < sectors; ++i) {
        if (!disc_read_sector(cd.location, destination + std::size_t(i) * sector_bytes))
            return 0;
        ++cd.location;
    }
    // The library pauses after the transfer; that command completes as an event.
    interrupt_raise(event_class_cdrom, event_spec_cd_complete);
    return 1;
}

int CdReadSync(int, u_char *result) {
    if (result)
        result[0] = 0x02;
    return 0;
}

int CdRead2(int mode) {
    cd.mode = static_cast<kf::u32>(mode);
    cd.xa = {};
    cd.stream_start_ns = kf::console_clock_ns();
    cd.stream_sectors = 0;
    cd.reading = true;
    cd.streaming = true;
    return 1;
}

// Retail returns the callback replaced; the game never asks.
void CdReadyCallback(void (*func)()) { cd.ready_callback = func; }
void CdDataCallback(void (*func)()) { cd.data_callback = func; }

void StSetRing(u_int *, u_int) {
    cd.frame_locked = false;
}

void StSetStream(u_int, u_int, u_int, void (*)(), void (*)()) {
    cd.frame_locked = false;
}

// Assembles the next movie frame from its stream sectors, each placed by its
// own chunk index; audio and other sectors interleaved with them are skipped.
// The frame is held in runtime storage until StFreeRing releases it.
u_int StGetNext(u_int **addr, u_int **header) {
    if (!cd.streaming || cd.frame_locked)
        return 1;
    // A frame's sectors lie within this many sectors of its first.
    constexpr int sector_search_limit = 256;
    std::array<kf::u8, sector_bytes> sector{};
    std::optional<kf::u32> frame_number;
    kf::u16 chunks_seen = 0;
    kf::u16 chunk_count = 0;
    for (int guard = 0; guard < sector_search_limit; ++guard) {
        if (!read_stream_sector(cd.location, sector)) {
            cd.streaming = false;
            return 1;
        }
        ++cd.location;
        if (le16(sector.data()) != stream_magic)
            continue;
        const kf::u16 index = le16(sector.data() + 4);
        const kf::u16 count = le16(sector.data() + 6);
        const kf::u32 number = le32(sector.data() + 8);
        if (count == 0 || index >= count)
            continue;
        if (!frame_number) {
            // Start at a frame's first chunk.
            if (index != 0)
                continue;
            frame_number = number;
            chunk_count = count;
            std::memcpy(cd.frame_header.data(), sector.data(), stream_header_bytes);
            cd.frame.assign(std::size_t(count) * stream_payload_bytes, 0);
        } else if (number != *frame_number || count != chunk_count) {
            continue;
        }
        std::memcpy(cd.frame.data() + std::size_t(index) * stream_payload_bytes,
                    sector.data() + stream_header_bytes, stream_payload_bytes);
        if (++chunks_seen < chunk_count)
            continue;
        *addr = reinterpret_cast<u_int *>(cd.frame.data());
        *header = reinterpret_cast<u_int *>(cd.frame_header.data());
        cd.frame_locked = true;
        return 0;
    }
    return 1;
}

u_int StFreeRing(u_int *) {
    cd.frame_locked = false;
    return 0;
}
}
