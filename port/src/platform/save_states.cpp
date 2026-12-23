#include <kf/platform/analog.h>
#include <kf/platform/console_clock.h>
#include <kf/platform/death_reload.h>
#include <kf/platform/fuzz.h>
#include <kf/platform/game_bridge.h>
#include <kf/platform/game_hooks.h>
#include <kf/platform/hit_flash.h>
#include <kf/platform/host.h>
#include <kf/platform/interface.h>
#include <kf/platform/machine_state.h>
#include <kf/platform/save_states.h>
#include <kf/platform/screen_message.h>

#include "../runtime/runtime.h"

#include <verdite/agent.h>
#include <verdite/state_trace.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <memory>
#include <sstream>
#include <string_view>
#include <utility>

namespace kf {
namespace {
constexpr std::uint64_t ns_per_ms = 1'000'000;
constexpr std::uint64_t save_waits_ms = 1000;     // then a save is refused
constexpr std::uint64_t load_waits_ms = 1000;     // then the player is told what a load waits for
constexpr const char *this_game = "kings-field-us-decomp"; // the label's "game"
constexpr const char *save_title = "Save state", *load_title = "Load state";

struct PendingSave {
    int slot;
    std::uint64_t asked_ns; // host clock
};
struct PendingFile {
    std::filesystem::path path;
    std::uint64_t asked_ns; // host clock
};
struct PendingLoad {
    verdite::StatePlace place;
    verdite::StateFile state; // read, and its label checked
    std::uint64_t asked_ns;   // host clock
    bool told = false;        // that it waits for a menu to close
};
struct TestSave { // KF_STATE_SAVE
    std::uint64_t update;
    int slot;
};

struct SaveStates {
    std::unique_ptr<verdite::StateStore> store; // null while they are off
    SaveStateOptions options;
    std::vector<StateCompanion> companions;
    std::optional<PendingSave> save;
    std::optional<PendingFile> file;
    std::optional<PendingLoad> load;
    std::optional<verdite::StatePlace> newest; // since the memory card was last used
    std::string last_message;
    std::uint64_t updates = 0;  // GAME's, goes on from a loaded state's
    bool in_play = false;       // GAME has had an update since it was loaded
    bool starting_game = false; // GAME was loaded for the pending load
    std::vector<TestSave> test_saves;
    std::optional<int> test_load;
};
SaveStates states;

void say(const char *title, const std::string &text) {
    states.last_message = text;
    std::printf("kf2: %s: %s\n", title, text.c_str());
    std::fflush(stdout);
    verdite::agent_note("{\"saveState\":" + verdite::json_quote(text) + "}");
    if (states.in_play)
        screen_message(title, text);
    else // at the title or in a movie the game has no messages
        interface_notice(std::string(title) + ": " + text);
}

std::string name_of(verdite::StatePlace place) {
    return place.kind == verdite::StatePlace::Kind::slot ? "Slot " + std::to_string(place.number) : "That earlier save";
}

// GAME.EXE's bytes on this disc: a state goes with its data and its text.
std::string disc_fingerprint() {
    static const std::string known = [] {
        constexpr std::size_t sector_bytes = 2048;
        u32 lba = 0, size = 0;
        if (!psx::disc_find("\\GAME.EXE;1", &lba, &size))
            return std::string("unknown");
        std::vector<std::byte> bytes((size + sector_bytes - 1) / sector_bytes * sector_bytes);
        for (std::size_t at = 0; at < bytes.size(); at += sector_bytes)
            if (!psx::disc_read_sector(lba + static_cast<u32>(at / sector_bytes), reinterpret_cast<u8 *>(&bytes[at])))
                return std::string("unknown");
        std::array<char, 32> text{};
        std::snprintf(text.data(), text.size(), "%016llx",
                      static_cast<unsigned long long>(verdite::trace_hash(bytes)));
        return std::string(text.data());
    }();
    return known;
}

verdite::StateLabel label_now() {
    const KfGamePlayer player = kf_game_player();
    return {{"game", this_game},
            {"disc", disc_fingerprint()},
            {"layout", machine_layout()},
            {"time", std::to_string(static_cast<long long>(std::time(nullptr)))},
            {"map", std::to_string(player.region)},
            {"level", std::to_string(kf_game_player_level())},
            {"hp", std::to_string(player.hp)},
            {"maxhp", std::to_string(player.max_hp)},
            {"updates", std::to_string(states.updates)}};
}

std::string_view field(const verdite::StateLabel &label, const char *key) {
    const auto at = label.find(key);
    return at == label.end() ? std::string_view() : std::string_view(at->second);
}

long long number(const verdite::StateLabel &label, const char *key) {
    const std::string_view text = field(label, key);
    long long value = 0;
    std::from_chars(text.data(), text.data() + text.size(), value);
    return value;
}

// Why a state cannot load in this build, or an empty string.
std::string refusal(const verdite::StateLabel &label) {
    if (field(label, "game") != this_game)
        return "it is another game's";
    if (field(label, "layout") != machine_layout())
        return "it was made by another version of the port";
    if (field(label, "disc") != disc_fingerprint())
        return "it was made with a different disc image";
    return "";
}

void could_not_load(verdite::StatePlace place, const std::string &why) {
    if (states.newest == place)
        states.newest.reset(); // a death goes back to the memory card's save instead
    say(load_title, name_of(place) + " was not loaded: " + why + ".");
}

// ---- between two updates

struct StateNow {
    verdite::StateFile state;
    std::string problem; // empty when it is whole
};
StateNow state_now() {
    MachineCapture machine = machine_capture();
    if (machine.blocks.empty())
        return {{}, machine.problem};
    for (const StateCompanion &companion : states.companions)
        machine.blocks.push_back({companion.name, companion.capture()});
    return {{label_now(), std::move(machine.blocks)}, ""};
}

void run_save_file(const std::filesystem::path &path) {
    StateNow now = state_now();
    if (now.problem.empty())
        states.store->save_file(path, std::move(now.state));
    else
        std::fprintf(stderr, "kf2: no save state with the recording: %s\n", now.problem.c_str());
}

void run_save(int slot) {
    StateNow now = state_now();
    if (!now.problem.empty()) {
        say(save_title, "That did not work: " + now.problem + ".");
        return;
    }
    states.store->save(slot, std::move(now.state));
    if (kf_game_player().hp > 0)
        states.newest = verdite::StatePlace{verdite::StatePlace::Kind::slot, slot};
}

std::vector<std::function<void()>> read_companions(const std::vector<verdite::StateBlock> &blocks) {
    std::vector<std::function<void()>> steps;
    for (const StateCompanion &companion : states.companions) {
        const auto block =
            std::ranges::find_if(blocks, [&](const auto &one) { return one.name == companion.name; });
        if (block == blocks.end())
            continue;
        if (auto step = companion.read(block->bytes))
            steps.push_back(std::move(step));
        else
            std::fprintf(stderr, "kf2: the save state's %s block was left out\n", companion.name);
    }
    return steps;
}

// What the port remembers of the game from one update to the next.
void forget_the_update_before() {
    analog_forget();
    death_reload_forget();
    hit_flash_forget();
    host_drop_mouse_motion();
}

void run_load(PendingLoad load) {
    const auto companions = read_companions(load.state.blocks);
    const MachineRead machine = machine_read(std::move(load.state.blocks));
    if (!machine.put_back) {
        could_not_load(load.place, machine.problem);
        return;
    }
    machine.put_back();
    for (const auto &put_back : companions)
        put_back();
    forget_the_update_before();
    states.updates = static_cast<std::uint64_t>(std::max(0LL, number(load.state.label, "updates")));
    fuzz_resume(states.updates);
    states.newest.reset();
    if (kf_game_player().hp > 0)
        states.newest = load.place;
    say(load_title, name_of(load.place) + " loaded.");
}

// ---- the test switches

bool is_slot(int slot) { return slot >= 0 && slot < verdite::state_slot_count; }

void read_test_switches() {
    if (const char *slot = std::getenv("KF_STATE_LOAD"); slot && is_slot(std::atoi(slot)))
        states.test_load = std::atoi(slot);
    const char *saves = std::getenv("KF_STATE_SAVE");
    std::istringstream items(saves ? saves : "");
    for (std::string item; std::getline(items, item, ',');) {
        TestSave save{};
        char colon = 0;
        if (std::istringstream words(item); words >> save.update >> colon >> save.slot && colon == ':' && is_slot(save.slot))
            states.test_saves.push_back(save);
        else
            std::fprintf(stderr, "kf2: KF_STATE_SAVE is <update>:<slot>[,...], not %s\n", item.c_str());
    }
}

std::string age(long long made) {
    const long long seconds = std::max(0LL, static_cast<long long>(std::time(nullptr)) - made);
    if (seconds < 60)
        return "just now";
    if (seconds < 3600)
        return std::to_string(seconds / 60) + " min ago";
    if (seconds < 86400)
        return std::to_string(seconds / 3600) + " h ago";
    return std::to_string(seconds / 86400) + " d ago";
}
} // namespace

void save_states_set_options(const SaveStateOptions &options) { states.options = options; }

void save_states_start(const std::string &user_folder) {
    const char *off = std::getenv("KF_STATES"), *folder = std::getenv("KF_STATES_DIR");
    if (off && std::strcmp(off, "0") == 0)
        return;
    states.store = std::make_unique<verdite::StateStore>(folder && *folder ? folder : user_folder + "states");
    read_test_switches();
}

void save_states_request_save(int slot) {
    if (!states.store || !is_slot(slot))
        return;
    if (!states.in_play) {
        say(save_title, "There is nothing to save yet.");
        return;
    }
    states.save = PendingSave{slot, host_clock_ns()};
}

void save_states_request_file(const std::filesystem::path &path) {
    if (states.store && states.in_play)
        states.file = PendingFile{path, host_clock_ns()};
}

void save_states_request_load(verdite::StatePlace place) {
    if (!states.store)
        return;
    states.store->finish(); // the place may be what is being written
    if (!states.store->label(place)) {
        // Not one of ours, or nothing there: the reader knows which.
        const auto read = states.store->load(place);
        if (read.problem == "the file could not be read")
            say(load_title, name_of(place) + " is empty.");
        else
            could_not_load(place, read.problem);
        return;
    }
    auto read = states.store->load(place);
    if (!read.state) {
        could_not_load(place, read.problem);
        return;
    }
    if (const std::string why = refusal(read.state->label); !why.empty()) {
        could_not_load(place, why);
        return;
    }
    states.load = PendingLoad{place, std::move(*read.state), host_clock_ns()};
}

void save_states_save_key() { save_states_request_save(states.options.slot); }
void save_states_load_key() { save_states_request_load({verdite::StatePlace::Kind::slot, states.options.slot}); }

std::optional<std::string> save_states_describe(verdite::StatePlace place) {
    const auto label = states.store ? states.store->label(place) : std::nullopt;
    if (!label)
        return std::nullopt;
    const auto text = [&](const char *key) { return std::string(field(*label, key)); };
    return "area " + text("map") + ", level " + text("level") + ", HP " + text("hp") + "/" + text("maxhp") + ", " +
           age(number(*label, "time"));
}

std::vector<verdite::StatePlace> save_states_history() {
    return states.store ? states.store->history() : std::vector<verdite::StatePlace>{};
}

const std::string &save_states_last_message() { return states.last_message; }

void save_states_carry(const StateCompanion &companion) { states.companions.push_back(companion); }

bool save_states_newest() { return states.store && states.newest.has_value(); }

void save_states_reload_newest() {
    if (states.newest)
        save_states_request_load(*states.newest);
}

void save_states_between_updates() {
    if (!states.store)
        return;
    states.in_play = true;
    states.starting_game = false;
    if (auto load = std::exchange(states.load, std::nullopt)) {
        states.save.reset();
        run_load(std::move(*load));
    }
    std::erase_if(states.test_saves, [](const TestSave &test) {
        if (test.update != states.updates)
            return false;
        run_save(test.slot);
        return true;
    });
    if (const auto save = std::exchange(states.save, std::nullopt))
        run_save(save->slot);
    if (const auto file = std::exchange(states.file, std::nullopt))
        run_save_file(file->path);
    ++states.updates;
}

void save_states_poll() {
    if (!states.store)
        return;
    for (const auto &written : states.store->take_written()) {
        if (!written.slot) {
            if (!written.problem.empty())
                std::fprintf(stderr, "kf2: no save state with the recording: %s\n", written.problem.c_str());
            continue;
        }
        const std::string slot = "slot " + std::to_string(*written.slot);
        say(save_title, written.problem.empty() ? "Saved to " + slot + "."
                                                : "The file could not be written: " + written.problem + ".");
    }
    const std::uint64_t now = host_clock_ns();
    if (states.save && now - states.save->asked_ns > save_waits_ms * ns_per_ms) {
        states.save.reset();
        say(save_title, "Not now: close this first.");
    }
    if (states.file && now - states.file->asked_ns > save_waits_ms * ns_per_ms) {
        states.file.reset();
        std::fprintf(stderr, "kf2: no save state with the recording: a menu was open\n");
    }
    if (states.load && states.in_play && !states.load->told &&
        now - states.load->asked_ns > load_waits_ms * ns_per_ms) {
        states.load->told = true;
        say(load_title, "It loads when you close this.");
    }
}

void save_states_program_started() {
    states.in_play = false;
    states.save.reset();
    states.file.reset();
}

void save_states_after_vblank() {
    if (!states.store || states.in_play || states.starting_game)
        return;
    if (const auto slot = std::exchange(states.test_load, std::nullopt))
        save_states_request_load({verdite::StatePlace::Kind::slot, *slot});
    if (!states.load)
        return;
    states.starting_game = true;
    psx::program_abandon_for(psx::Program::Game);
}
} // namespace kf

// Game thread: GAME's start, where it asks for a new game or a saved one.
extern "C" int kf_hook_skip_start_menu(void) { return kf::states.load.has_value(); }

// Game thread: the memory card was written or read by the player's choice.
extern "C" void kf_hook_card_used(void) { kf::states.newest.reset(); }
