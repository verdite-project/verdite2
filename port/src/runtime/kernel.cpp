#include "linked_section.h"
#include "machine_part.h"
#include "runtime.h"
#include "state_memory.h"

#include <kf/platform/host.h>
#include <kf/platform/profiler.h>
#include <kf/platform/agent.h>
#include <kf/platform/crash_report.h>
#include <kf/platform/save_states.h>
#include <kf/psx/sdk.h>

#include <algorithm>
#include <array>
#include <cstdarg>
#include <csetjmp>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <dirent.h>
#include <sys/stat.h>

// Kernel, BIOS and C-library services for the original programs, plus the
// program loader that replaces overlay loading in a single host executable.

extern "C" {
void kf_psx_main(void);
void kf_open_main(void);
void kf_game_main(void);
void kf_end_main(void);
}

// Each program's mutable globals are placed in its own sections by the
// generated program wrappers.
KF_LINKED_SECTIONS(psx)
KF_LINKED_SECTIONS(open)
KF_LINKED_SECTIONS(game)
KF_LINKED_SECTIONS(end)

u_char kf_psx_overlay_request;
u_char kf_psx_overlay_mailbox_flag;

namespace kf::psx {
namespace {
std::jmp_buf program_left; // Exec, waiting for the running program
struct ProgramImage {
    const char *disc_name;
    void (*main)();
    LinkedSection data, bss;
    std::vector<char> initial_data;
};

std::array<ProgramImage, static_cast<std::size_t>(Program::Count)> programs = {{
    {"PSX.EXE", kf_psx_main, KF_LINKED_DATA(psx), KF_LINKED_BSS(psx), {}},
    {"OPEN.EXE", kf_open_main, KF_LINKED_DATA(open), KF_LINKED_BSS(open), {}},
    {"GAME.EXE", kf_game_main, KF_LINKED_DATA(game), KF_LINKED_BSS(game), {}},
    {"END.EXE", kf_end_main, KF_LINKED_DATA(end), KF_LINKED_BSS(end), {}},
}};

// A first-fit heap over the region a program passes to InitHeap, so each
// program keeps its retail heap budget and loses its heap when replaced.
struct HeapBlock {
    u32 size; // payload bytes
    bool used;
};
constexpr std::size_t heap_alignment = 8;
constexpr std::size_t heap_header = sizeof(HeapBlock);
static_assert(heap_header == 8);
std::vector<unsigned char> heap_storage;

std::size_t align_up(std::size_t value) { return (value + heap_alignment - 1) & ~(heap_alignment - 1); }
HeapBlock *heap_block(std::size_t offset) { return reinterpret_cast<HeapBlock *>(heap_storage.data() + offset); }

u32 random_state = 1;

struct Event {
    unsigned int descriptor;
    int spec, mode;
    void (*handler)();
    bool open, enabled, delivered;
};
std::array<Event, 32> events;
constexpr int event_id_base = 0xf1000000;

std::string saves_directory = "saves";

// The memory card is a directory: "bu00:NAME" is the file NAME in it.
constexpr int card_write = 0x0002;
constexpr int card_create = 0x0200;
constexpr std::size_t card_block_bytes = 8192;
struct CardFile {
    std::FILE *stream;
};
std::array<CardFile, 8> card_files;
std::vector<std::pair<std::string, int>> card_listing;
std::size_t card_listing_index;

bool card_path(const char *device_path, std::string &path) {
    if (std::strncmp(device_path, "bu00:", 5) != 0)
        return false;
    std::string name = device_path + 5;
    while (!name.empty() && name.back() == ' ')
        name.pop_back();
    if (name == "*") {
        path = saves_directory;
        return true;
    }
    if (name.empty() || name.find_first_of("/\\") != std::string::npos || name[0] == '.')
        return false;
    std::error_code error; // opening the file reports a folder that is not there
    std::filesystem::create_directories(saves_directory, error);
    path = saves_directory + "/" + name;
    return true;
}
}

// Section copies span every global of a program, including the redzones an
// address sanitizer places between them, so they bypass instrumentation.
__attribute__((no_sanitize("address"))) void copy_section(char *destination, const char *source, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i)
        destination[i] = source[i];
}

__attribute__((no_sanitize("address"))) void clear_section(char *destination, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i)
        destination[i] = 0;
}

LinkedGlobals program_globals(Program program) {
    const ProgramImage &image = programs.at(static_cast<std::size_t>(program));
    return {image.data, image.bss};
}

void programs_capture_initial_state() {
    state_memory_start();
    for (auto &program : programs) {
        program.initial_data.resize(program.data.size());
        copy_section(program.initial_data.data(), program.data.start, program.initial_data.size());
    }
}

void programs_run_boot() {
    programs[static_cast<std::size_t>(Program::Psx)].main();
}

std::span<unsigned char> heap_bytes() { return heap_storage; }

void set_saves_directory(const char *directory) { saves_directory = directory; }

namespace {
struct PendingInterrupt {
    unsigned int descriptor;
    int spec;
};
std::vector<PendingInterrupt> pending_interrupts;
bool in_critical_section;
bool dispatching;
constexpr int event_mode_interrupt = 0x1000;
constexpr std::size_t maximum_interrupts_per_dispatch = 1u << 16;
}

bool interrupt_enabled(unsigned int descriptor, int spec) {
    for (const auto &event : events)
        if (event.open && event.enabled && event.descriptor == descriptor && (event.spec & spec) != 0)
            return true;
    return false;
}

void interrupt_raise(unsigned int descriptor, int spec) {
    // A disabled event misses the interrupt, as on the console.
    if (interrupt_enabled(descriptor, spec))
        pending_interrupts.push_back({descriptor, spec});
}

void interrupts_dispatch() {
    if (in_critical_section || dispatching)
        return;
    dispatching = true;
    for (std::size_t count = 0; count < maximum_interrupts_per_dispatch; ++count) {
        if (pending_interrupts.empty() && !cd_service_stream())
            break;
        if (pending_interrupts.empty())
            continue;
        const auto interrupt = pending_interrupts.front();
        pending_interrupts.erase(pending_interrupts.begin());
        for (auto &event : events) {
            if (!event.open || !event.enabled || event.descriptor != interrupt.descriptor ||
                (event.spec & interrupt.spec) == 0)
                continue;
            if (event.mode == event_mode_interrupt && event.handler)
                event.handler();
            else
                event.delivered = true;
        }
    }
    dispatching = false;
}

void event_deliver(unsigned int descriptor, int spec) {
    interrupt_raise(descriptor, spec);
}

// The events, the interrupts waiting for them, and the C library's rand. An
// open memory card file is never part of a state: none is open between updates.
namespace {
constexpr std::size_t most_pending_interrupts = 1u << 16;
struct SavedEvent {
    unsigned int descriptor;
    int spec, mode;
    u8 open, enabled, delivered, unused;
    SavedAddress handler;
};
static_assert(sizeof(SavedEvent) == 24);

std::string capture_kernel(verdite::ByteWriter &out) {
    if (dispatching)
        return "an interrupt is running";
    for (const Event &event : events) {
        const auto handler = address_save(reinterpret_cast<const void *>(event.handler));
        if (!handler)
            return "an event's handler has no name in a state";
        out.value(SavedEvent{event.descriptor, event.spec, event.mode, event.open, event.enabled, event.delivered, 0,
                             *handler});
    }
    out.list(std::span<const PendingInterrupt>(pending_interrupts));
    out.value(static_cast<u8>(in_critical_section));
    out.value(random_state);
    return "";
}

std::function<void()> read_kernel(verdite::ByteReader &in) {
    std::array<Event, 32> read_events{};
    for (Event &event : read_events) {
        const auto saved = in.value<SavedEvent>();
        const auto handler = saved ? address_load(saved->handler, 0) : std::nullopt;
        // A handler is a function or nothing, never a place in memory.
        if (!handler || saved->handler.kind == AddressKind::memory)
            return nullptr;
        event = {saved->descriptor, saved->spec, saved->mode, reinterpret_cast<void (*)()>(*handler),
                 saved->open != 0, saved->enabled != 0, saved->delivered != 0};
    }
    const auto pending = in.list<PendingInterrupt>(most_pending_interrupts);
    const auto critical = in.value<u8>();
    const auto random = in.value<u32>();
    if (!pending || !critical || !random)
        return nullptr;
    return [read_events, pending = *pending, critical = *critical != 0, random = *random] {
        events = read_events;
        pending_interrupts = pending;
        in_critical_section = critical;
        random_state = random;
    };
}
} // namespace

[[noreturn]] void program_abandon_for(Program next) {
    // What a program's own ending gives back: its events and the drive.
    events = {};
    pending_interrupts.clear();
    in_critical_section = false;
    cd_stop_stream();
    CdReadyCallback(nullptr);
    CdDataCallback(nullptr);
    kf_psx_overlay_request = static_cast<u_char>(static_cast<int>(next) - static_cast<int>(Program::Open));
    std::longjmp(program_left, 1);
}

const MachinePart kernel_part = {"kernel", capture_kernel, read_kernel};

[[noreturn]] void unimplemented(const char *function) {
    std::string message = "Unimplemented PlayStation library call: ";
    message += function;
    host_fail(message.c_str());
}

void warn_once(const char *function) {
    static std::vector<const char *> reported;
    for (const auto *name : reported)
        if (name == function)
            return;
    reported.push_back(function);
    std::fprintf(stderr, "kf2: %s is not implemented yet; continuing.\n", function);
}
} // namespace kf::psx

using namespace kf::psx;

extern "C" {
void kf_psx_note_unported(const char *what) { warn_once(what); }

// The port never installs a VSync callback, so there is none to stop.
void StopCallback(void) {}

// ------------------------------------------------------------ program loading
// KF_START_PROGRAM=END.EXE (or GAME.EXE) replaces the first program PSX.EXE
// loads, for diagnostic runs of a program that is otherwise reached only by play.
const char *first_program_override(const char *requested) {
    static bool first = true;
    if (!first)
        return requested;
    first = false;
    const char *start = std::getenv("KF_START_PROGRAM");
    return start && *start ? start : requested;
}

int Load(const char *name, struct EXEC *header) {
    const char *base = std::strchr(name, ':');
    base = first_program_override(base ? base + 1 : name);
    for (std::size_t i = 0; i < programs.size(); ++i) {
        if (std::strncmp(base, programs[i].disc_name, std::strlen(programs[i].disc_name)) == 0) {
            std::memset(header, 0, sizeof *header);
            header->pc0 = static_cast<unsigned int>(i);
            return 1;
        }
    }
    return 0;
}

int Exec(struct EXEC *header, int, char **) {
    auto &program = programs.at(header->pc0);
    // Reloading an executable restores its initialized data and clears its BSS.
    copy_section(program.data.start, program.initial_data.data(), program.initial_data.size());
    clear_section(program.bss.start, program.bss.size());
    std::printf("kf2: running %s\n", program.disc_name);
    kf::crash_report_note_program(program.disc_name);
    kf::agent_note_program();
    kf::profiler_program_started();
    kf::save_states_program_started();
    std::fflush(stdout);
    // Back here when the program ends, or when program_abandon_for leaves it.
    if (setjmp(program_left) == 0)
        program.main();
    return 1;
}

void SetMem(int) {}
int _96_init(void) { return 0; }
int _96_remove(void) { return 0; }
void EnterCriticalSection(void) { in_critical_section = true; }
void ExitCriticalSection(void) {
    in_critical_section = false;
    interrupts_dispatch();
}

// ------------------------------------------------------------------ events
int OpenEvent(unsigned int descriptor, int spec, int mode, void (*handler)()) {
    for (std::size_t i = 0; i < events.size(); ++i) {
        if (!events[i].open) {
            events[i] = {descriptor, spec, mode, handler, true, false, false};
            return event_id_base | static_cast<int>(i);
        }
    }
    return -1;
}

static Event *find_event(int id) {
    const auto index = static_cast<std::size_t>(id & 0xffff);
    if ((id & ~0xffffL) != event_id_base || index >= events.size() || !events[index].open)
        return nullptr;
    return &events[index];
}

int EnableEvent(int id) {
    if (auto *event = find_event(id)) {
        event->enabled = true;
        return 1;
    }
    return 0;
}

int DisableEvent(int id) {
    if (auto *event = find_event(id)) {
        event->enabled = false;
        return 1;
    }
    return 0;
}

int TestEvent(int id) {
    // Polling an event is a safe point for pending deliveries.
    interrupts_dispatch();
    if (auto *event = find_event(id)) {
        if (event->delivered) {
            event->delivered = false;
            return 1;
        }
    }
    return 0;
}

int UnDeliverEvent(int id) {
    if (auto *event = find_event(id))
        event->delivered = false;
    return 1;
}

int CloseEvent(int id) {
    if (auto *event = find_event(id)) {
        *event = {};
        return 1;
    }
    return 0;
}

// -------------------------------------------------------------------- heap
void InitHeap(void *, int size) {
    const std::size_t bytes = size > 0 ? static_cast<std::size_t>(size) : 0;
    heap_storage.assign(align_up(bytes) + heap_header, 0);
    *heap_block(0) = {static_cast<kf::u32>(heap_storage.size() - heap_header), false};
}

void *kf_psx_malloc(std::size_t size) {
    const std::size_t want = align_up(size ? size : 1);
    for (std::size_t offset = 0; offset + heap_header <= heap_storage.size();) {
        auto *block = heap_block(offset);
        if (!block->used && block->size >= want) {
            if (block->size >= want + heap_header + heap_alignment) {
                *heap_block(offset + heap_header + want) = {static_cast<kf::u32>(block->size - want - heap_header), false};
                block->size = static_cast<kf::u32>(want);
            }
            block->used = true;
            return heap_storage.data() + offset + heap_header;
        }
        offset += heap_header + block->size;
    }
    return nullptr;
}

void kf_psx_free(void *allocation) {
    if (!allocation || heap_storage.empty())
        return;
    auto *bytes = static_cast<unsigned char *>(allocation);
    if (bytes < heap_storage.data() + heap_header || bytes >= heap_storage.data() + heap_storage.size())
        return;
    reinterpret_cast<HeapBlock *>(bytes - heap_header)->used = false;
    // Coalesce adjacent free blocks.
    for (std::size_t offset = 0; offset + heap_header <= heap_storage.size();) {
        auto *block = heap_block(offset);
        const std::size_t next = offset + heap_header + block->size;
        if (!block->used && next + heap_header <= heap_storage.size() && !heap_block(next)->used) {
            block->size += static_cast<kf::u32>(heap_header) + heap_block(next)->size;
            continue;
        }
        offset = next;
    }
}

int kf_psx_heap_used(void) {
    std::size_t used = 0;
    for (std::size_t offset = 0; offset + heap_header <= heap_storage.size();) {
        const HeapBlock &block = *heap_block(offset);
        used += block.used ? heap_header + block.size : 0;
        offset += heap_header + block.size;
    }
    return static_cast<int>(used);
}

// --------------------------------------------------------------- C library
void *kf_psx_memcpy(void *destination, const void *source, std::size_t size) {
    return std::memmove(destination, source, size);
}
void *kf_psx_memset(void *destination, int value, std::size_t size) {
    return std::memset(destination, value, size);
}
int kf_psx_rand(void) {
    random_state = random_state * 1103515245u + 12345u;
    return static_cast<int>((random_state >> 16) & 0x7fff);
}
void kf_psx_srand(unsigned int seed) { random_state = seed; }
unsigned int kf_psx_random_state(void) { return random_state; }
int kf_psx_printf(const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    const int result = std::vprintf(format, arguments);
    va_end(arguments);
    return result;
}
void kf_psx_exit(int status) { std::exit(status); }
char *kf_psx_strcpy(char *destination, const char *source) { return std::strcpy(destination, source); }
char *kf_psx_strcat(char *destination, const char *source) { return std::strcat(destination, source); }
int kf_psx_strncmp(const char *left, const char *right, std::size_t count) {
    return std::strncmp(left, right, count);
}
int kf_psx_abs(int value) { return value < 0 ? -value : value; }
int kf_psx_atoi(const char *string) { return std::atoi(string); }

// ----------------------------------------------- memory card (BIOS devices)
// The card is a directory of save files; device names select no hardware.
void InitCARD(int) {}
int StartCARD(void) { return 1; }
int StopCARD(void) { return 1; }
void ChangeClearPAD(int) {}
void _bu_init(void) {}
int _card_info(int) {
    event_deliver(0xf4000001, 0x0004);
    return 1;
}

int kf_psx_delete(const char *name);
struct DIRENTRY *kf_psx_nextfile(struct DIRENTRY *entry);

int kf_psx_open(const char *name, int mode) {
    std::string path;
    if (!card_path(name, path))
        return -1;
    for (std::size_t handle = 0; handle < card_files.size(); ++handle) {
        auto &file = card_files[handle];
        if (file.stream)
            continue;
        if (mode & card_create) {
            // The block count in the high half sizes the new file.
            const long blocks = std::max(1, (mode >> 16) & 0xffff);
            if (std::FILE *existing = std::fopen(path.c_str(), "rb")) {
                std::fclose(existing);
                return -1;
            }
            file.stream = std::fopen(path.c_str(), "w+b");
            if (!file.stream)
                return -1;
            const std::vector<char> zero(static_cast<std::size_t>(blocks) * card_block_bytes, 0);
            std::fwrite(zero.data(), 1, zero.size(), file.stream);
            std::fflush(file.stream);
            std::rewind(file.stream);
        } else {
            file.stream = std::fopen(path.c_str(), (mode & card_write) ? "r+b" : "rb");
            if (!file.stream)
                return -1;
        }
        return static_cast<int>(handle);
    }
    return -1;
}

int kf_psx_close(int handle) {
    if (handle < 0 || static_cast<std::size_t>(handle) >= card_files.size() || !card_files[handle].stream)
        return -1;
    std::fflush(card_files[handle].stream);
    std::fclose(card_files[handle].stream);
    card_files[handle].stream = nullptr;
    return handle;
}

int kf_psx_lseek(int handle, int offset, int origin) {
    if (handle < 0 || static_cast<std::size_t>(handle) >= card_files.size() || !card_files[handle].stream)
        return -1;
    if (std::fseek(card_files[handle].stream, offset, origin == 1 ? SEEK_CUR : origin == 2 ? SEEK_END : SEEK_SET))
        return -1;
    return std::ftell(card_files[handle].stream);
}

int kf_psx_read(int handle, void *buffer, int length) {
    if (handle < 0 || static_cast<std::size_t>(handle) >= card_files.size() || !card_files[handle].stream ||
        length < 0)
        return -1;
    return static_cast<int>(std::fread(buffer, 1, static_cast<std::size_t>(length), card_files[handle].stream));
}

int kf_psx_write(int handle, const void *buffer, int length) {
    if (handle < 0 || static_cast<std::size_t>(handle) >= card_files.size() || !card_files[handle].stream ||
        length < 0)
        return -1;
    const auto written = std::fwrite(buffer, 1, static_cast<std::size_t>(length), card_files[handle].stream);
    std::fflush(card_files[handle].stream);
    return static_cast<int>(written);
}

int kf_psx_erase(const char *name) { return kf_psx_delete(name); }

int kf_psx_delete(const char *name) {
    std::string path;
    return card_path(name, path) && std::remove(path.c_str()) == 0 ? 1 : 0;
}

int kf_psx_format(const char *) {
    // Formatting would erase every save in the directory; keep files intact.
    warn_once("memory card formatting (saves are kept)");
    return 1;
}

struct DIRENTRY *kf_psx_firstfile(const char *pattern, struct DIRENTRY *entry) {
    card_listing.clear();
    card_listing_index = 0;
    std::string directory_pattern;
    if (!card_path(pattern, directory_pattern))
        return nullptr;
    if (DIR *directory = opendir(saves_directory.c_str())) {
        while (const dirent *item = readdir(directory)) {
            const std::string name = item->d_name;
            // Card files carry the product code of the release that wrote them:
            // BISLPS-00069 (JP) or BASLUS-00158 (US).
            const bool own_card_file = name.rfind("BISLPS", 0) == 0 || name.rfind("BASLUS", 0) == 0;
            if (name.size() >= sizeof entry->name || !own_card_file)
                continue;
            struct stat status {};
            if (stat((saves_directory + "/" + name).c_str(), &status) == 0 && S_ISREG(status.st_mode))
                card_listing.emplace_back(name, static_cast<int>(status.st_size));
        }
        closedir(directory);
    }
    std::sort(card_listing.begin(), card_listing.end());
    return kf_psx_nextfile(entry);
}

struct DIRENTRY *kf_psx_nextfile(struct DIRENTRY *entry) {
    if (card_listing_index >= card_listing.size())
        return nullptr;
    const auto &item = card_listing[card_listing_index++];
    std::memset(entry, 0, sizeof *entry);
    std::strncpy(entry->name, item.first.c_str(), sizeof entry->name - 1);
    entry->size = item.second;
    entry->attr = 0x51;
    return entry;
}
}
