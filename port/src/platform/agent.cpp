#include <kf/platform/agent.h>
#include <kf/platform/area_warp.h>
#include <kf/platform/death_reload.h>
#include <kf/platform/crash_report.h>
#include <kf/platform/bow_rumble.h>
#include <kf/platform/debug_commands.h>
#include <kf/platform/debug_tools.h>
#include <kf/platform/enemy_turn.h>
#include <kf/platform/fuzz.h>
#include <kf/platform/map_key.h>
#include <kf/platform/shortcut_hooks.h>
#include <kf/platform/shortcuts.h>
#include <kf/platform/flash_recorder.h>
#include <kf/platform/game_bridge.h>
#include <kf/platform/game_hooks.h>
#include <kf/platform/host.h>
#include <kf/platform/interface_commands.h>
#include <kf/platform/profiler.h>
#include <kf/platform/save_states.h>
#include <kf/platform/settings.h>

#include <verdite/agent.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace kf {
namespace {
constexpr int default_port = 27900; // Verdite1 27901, Verdite3 27903
constexpr std::uint64_t ns_per_ms = 1000000;
constexpr long default_hold_ms = 150, max_hold_ms = 600000;

struct Press {
    u32 buttons = 0;
    std::uint64_t until_ns = 0;
};
Press press;
struct StickHold {
    RawSticks sticks{};
    std::uint64_t until_ns = 0;
};
StickHold stick_hold;
struct KeyHold {
    SDL_Keycode key = SDLK_UNKNOWN;
    bool shift = false; // held with Left Shift
    std::uint64_t until_ns = 0;
};
KeyHold key_hold; // released by agent_poll when its time is up
// A virtual gamepad, attached on first use, so a press goes through the
// host's gamepad path as a real one does.
SDL_Joystick *virtual_pad = nullptr;
struct PadControl {
    SDL_GamepadButton button;
    SDL_GamepadAxis trigger; // or invalid, for a button
};
struct PadButtonHold {
    PadControl control;
    std::uint64_t until_ns;
};
std::optional<PadButtonHold> pad_button_hold;
struct MouseButtonHold {
    Uint8 button = 0;
    std::uint64_t until_ns = 0;
};
MouseButtonHold mouse_button_hold;
struct GyroStream {
    float rates[3] = {}; // radians a second about x, y, z
    std::uint64_t until_ns = 0;
};
GyroStream gyro_stream;

void push_mouse_button(Uint8 button, bool down) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    event.button.button = button;
    event.button.down = down;
    event.button.clicks = 1;
    SDL_PushEvent(&event);
}
// What is pressed through the window's events is let go by the wall clock: the
// game's stands still under a window of the interface.
std::uint64_t held_until_ns(long hold_ms) { return SDL_GetTicksNS() + static_cast<std::uint64_t>(hold_ms) * ns_per_ms; }

bool quit_requested;
bool game_updating; // GAME has reached its update loop since its program started
struct NumberPair {
    int first, second;
};
std::optional<NumberPair> message_request; // an archive and entry, shown between updates
bool save_menu_request;          // the save point's menu, opened between updates
std::optional<int> shop_request; // a shop by its kind, opened between updates
std::optional<int> hold_request; // an item held up as a pickup holds it, between updates
struct SaveLoad { // the last asked, and how it went
    int slot = 0;
    enum class State : u8 { none, asked, done, refused } state = State::none;
    std::string why;
};
SaveLoad save_load;
bool kill_request;               // the player dies between updates

struct ButtonName {
    const char *name;
    u32 mask; // PlayStation pad bits, as PadRead reports them
};
constexpr std::array<ButtonName, 14> button_names = {{
    {"up", 0x1000}, {"down", 0x4000}, {"left", 0x8000}, {"right", 0x2000},
    {"l1", 0x0004}, {"r1", 0x0008}, {"l2", 0x0001}, {"r2", 0x0002},
    {"triangle", 0x0010}, {"circle", 0x0020}, {"cross", 0x0040}, {"square", 0x0080},
    {"start", 0x0800}, {"select", 0x0100}}};

// The player has HP and a place before GAME's load screen and its first area
// load: a warp or a walk asked for then would wait, or be over, before it began.
bool in_area() { return game_updating && kf_game_player().in_area; }

std::string snapshot() {
    const KfGamePlayer player = kf_game_player();
    const bool playing = in_area();
    char text[384];
    int n = std::snprintf(text, sizeof text, "{\"inArea\":%s,\"mouseCaptured\":%s,\"clockMs\":%llu,\"picturesShown\":%llu",
                          playing ? "true" : "false", host_mouse_captured() ? "true" : "false",
                          static_cast<unsigned long long>(host_clock_ns() / ns_per_ms),
                          static_cast<unsigned long long>(host_pictures_shown()));
    if (playing)
        n += std::snprintf(text + n, sizeof text - static_cast<std::size_t>(n),
                           ",\"region\":%d,\"hp\":%d,\"maxHp\":%d,\"mp\":%d,\"maxMp\":%d,\"pos\":[%d,%d,%d],"
                           "\"yaw\":%d,\"pitch\":%d",
                           player.region, player.hp, player.max_hp, player.mp, player.max_mp, player.x, player.y,
                           player.z, player.yaw, player.pitch);
    return std::string(text, static_cast<std::size_t>(n)) + "}";
}

std::string do_state(verdite::AgentArgs) { return verdite::json_ok("state", ",\"state\":" + snapshot()); }

std::optional<u32> buttons_named(const std::string &names) {
    u32 buttons = 0;
    for (std::size_t at = 0; at <= names.size();) {
        const std::size_t end = std::min(names.find('+', at), names.size());
        const std::string name = names.substr(at, end - at);
        const auto entry = std::find_if(button_names.begin(), button_names.end(),
                                        [&](const ButtonName &button) { return name == button.name; });
        if (entry == button_names.end())
            return std::nullopt;
        buttons |= entry->mask;
        at = end + 1;
    }
    return buttons;
}

std::string do_press(verdite::AgentArgs args) {
    if (args.empty() || args.size() > 2)
        return verdite::json_error("press <button>[+<button>...] [holdMs=150]");
    const auto buttons = buttons_named(args[0]);
    if (!buttons)
        return verdite::json_error("no such button in '" + args[0] + "'; try help");
    long hold = default_hold_ms;
    if (args.size() > 1) {
        char *end = nullptr;
        hold = std::strtol(args[1].c_str(), &end, 10);
        if (*end || hold < 1 || hold > max_hold_ms)
            return verdite::json_error("holdMs must be 1..600000");
    }
    press = {*buttons, host_clock_ns() + static_cast<std::uint64_t>(hold) * ns_per_ms};
    return verdite::json_ok("press", ",\"button\":" + verdite::json_quote(args[0]) + ",\"holdMs\":" + std::to_string(hold));
}

std::string do_stick(verdite::AgentArgs args) {
    if (args.size() < 4 || args.size() > 5)
        return verdite::json_error("stick <leftX> <leftY> <rightX> <rightY> [holdMs=150], each -1..1, right and down positive");
    float axes[4];
    for (int i = 0; i < 4; ++i) {
        char *end = nullptr;
        axes[i] = std::strtof(args[static_cast<std::size_t>(i)].c_str(), &end);
        if (*end || !(axes[i] >= -1.0f && axes[i] <= 1.0f))
            return verdite::json_error("each axis must be -1..1");
    }
    long hold = default_hold_ms;
    if (args.size() == 5) {
        char *end = nullptr;
        hold = std::strtol(args[4].c_str(), &end, 10);
        if (*end || hold < 1 || hold > max_hold_ms)
            return verdite::json_error("holdMs must be 1..600000");
    }
    stick_hold = {{axes[0], axes[1], axes[2], axes[3]}, host_clock_ns() + static_cast<std::uint64_t>(hold) * ns_per_ms};
    return verdite::json_ok("stick", ",\"holdMs\":" + std::to_string(hold));
}

std::string do_mouse(verdite::AgentArgs args) {
    if (args.size() != 2)
        return verdite::json_error("mouse <dx> <dy> - pixels, right and down positive");
    float motion[2];
    for (int i = 0; i < 2; ++i) {
        char *end = nullptr;
        motion[i] = std::strtof(args[static_cast<std::size_t>(i)].c_str(), &end);
        if (*end || !(motion[i] >= -10000.0f && motion[i] <= 10000.0f))
            return verdite::json_error("each motion must be -10000..10000 pixels");
    }
    host_mouse_motion(motion[0], motion[1]);
    return verdite::json_ok("mouse");
}

void push_key(SDL_Keycode key, bool down, SDL_Keymod mod = SDL_KMOD_NONE) {
    SDL_Event event{};
    event.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    event.key.key = key;
    event.key.scancode = SDL_GetScancodeFromKey(key, nullptr);
    event.key.down = down;
    event.key.mod = mod;
    event.key.windowID = 0;
    SDL_PushEvent(&event);
}

void release_key_hold() {
    if (key_hold.key != SDLK_UNKNOWN)
        push_key(key_hold.key, false);
    if (key_hold.shift)
        push_key(SDLK_LSHIFT, false);
    key_hold = {};
}

std::string do_key(verdite::AgentArgs args) {
    if (args.empty() || args.size() > 2)
        return verdite::json_error("key [shift+]<SDL key name> [holdMs=150]");
    constexpr std::string_view shift_prefix = "shift+";
    const bool shift = args[0].starts_with(shift_prefix);
    const SDL_Keycode key = SDL_GetKeyFromName(args[0].c_str() + (shift ? shift_prefix.size() : 0));
    if (key == SDLK_UNKNOWN)
        return verdite::json_error("no key named '" + args[0] + "'");
    long hold = default_hold_ms;
    if (args.size() == 2) {
        char *end = nullptr;
        hold = std::strtol(args[1].c_str(), &end, 10);
        if (*end || hold < 1 || hold > max_hold_ms)
            return verdite::json_error("holdMs must be 1..600000");
    }
    release_key_hold();
    if (shift)
        push_key(SDLK_LSHIFT, true);
    push_key(key, true, shift ? SDL_KMOD_LSHIFT : SDL_KMOD_NONE);
    key_hold = {key, shift, held_until_ns(hold)};
    return verdite::json_ok("key", ",\"key\":" + verdite::json_quote(args[0]));
}

// The rumble the host last asked of the virtual gamepad, and the strongest.
// SDL calls Rumble on the thread that asked: the game thread.
struct RumbleSeen {
    Uint16 low = 0, high = 0, peak_low = 0, peak_high = 0;
    int requests = 0;
};
RumbleSeen rumble_seen;

bool virtual_pad_rumble(void *, Uint16 low, Uint16 high) {
    rumble_seen.low = low;
    rumble_seen.high = high;
    rumble_seen.peak_low = std::max(rumble_seen.peak_low, low);
    rumble_seen.peak_high = std::max(rumble_seen.peak_high, high);
    ++rumble_seen.requests;
    return true;
}

// Presses or lets go a control of the virtual gamepad: a button, or a trigger all the way.
void set_pad_control(const PadControl &control, bool down) {
    if (control.trigger != SDL_GAMEPAD_AXIS_INVALID)
        SDL_SetJoystickVirtualAxis(virtual_pad, control.trigger, down ? SDL_JOYSTICK_AXIS_MAX : SDL_JOYSTICK_AXIS_MIN);
    else if (control.button != SDL_GAMEPAD_BUTTON_INVALID)
        SDL_SetJoystickVirtualButton(virtual_pad, control.button, down);
}

// None for a name that is no button's and no trigger's.
std::optional<PadControl> pad_control_named(const std::string &name) {
    const SDL_GamepadAxis axis = SDL_GetGamepadAxisFromString(name.c_str());
    if (axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER)
        return PadControl{SDL_GAMEPAD_BUTTON_INVALID, axis};
    const SDL_GamepadButton button = SDL_GetGamepadButtonFromString(name.c_str());
    if (button == SDL_GAMEPAD_BUTTON_INVALID)
        return std::nullopt;
    return PadControl{button, SDL_GAMEPAD_AXIS_INVALID};
}

struct UsbIds {
    Uint16 vendor = 0, product = 0; // what SDL knows a pad's make by; 0 for none
};

// Plugs one in; 0 when it could not be.
SDL_JoystickID plug_in_virtual_pad(const char *name, UsbIds ids) {
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.vendor_id = ids.vendor;
    desc.product_id = ids.product;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    desc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    desc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    desc.name = name;
    static const SDL_VirtualJoystickSensorDesc sensors[] = {{SDL_SENSOR_GYRO, 200.0f}};
    desc.nsensors = 1;
    desc.Rumble = virtual_pad_rumble;
    desc.sensors = sensors;
    return SDL_AttachVirtualJoystick(&desc);
}

// The one the agent's presses are on.
bool attach_virtual_pad() {
    if (virtual_pad)
        return true;
    const SDL_JoystickID id = plug_in_virtual_pad("kf2 agent gamepad", {});
    if (id == 0)
        return false;
    virtual_pad = SDL_OpenJoystick(id);
    return virtual_pad != nullptr;
}

std::string do_pad_button(verdite::AgentArgs args) {
    if (args.empty() || args.size() > 2)
        return verdite::json_error("padbutton <SDL gamepad button name> [holdMs=150]");
    const std::optional<PadControl> control = pad_control_named(args[0]);
    if (!control)
        return verdite::json_error("no gamepad button named '" + args[0] + "'");
    long hold = default_hold_ms;
    if (args.size() == 2) {
        char *end = nullptr;
        hold = std::strtol(args[1].c_str(), &end, 10);
        if (*end || hold < 1 || hold > max_hold_ms)
            return verdite::json_error("holdMs must be 1..600000");
    }
    if (!attach_virtual_pad())
        return verdite::json_error(std::string("no virtual gamepad: ") + SDL_GetError());
    if (pad_button_hold)
        set_pad_control(pad_button_hold->control, false);
    set_pad_control(*control, true);
    pad_button_hold = {*control, held_until_ns(hold)};
    return verdite::json_ok("padbutton", ",\"button\":" + verdite::json_quote(args[0]));
}

std::string do_plug_pad(verdite::AgentArgs args) {
    constexpr UsbIds dualsense{0x054C, 0x0CE6};
    const bool is_dualsense = args.size() == 2 && args[1] == "dualsense";
    if (args.size() != 1 && !is_dualsense)
        return verdite::json_error("plugpad <name> [dualsense]");
    if (plug_in_virtual_pad(args[0].c_str(), is_dualsense ? dualsense : UsbIds{}) == 0)
        return verdite::json_error(std::string("no virtual gamepad: ") + SDL_GetError());
    std::string list;
    for (const GamepadDevice &pad : host_gamepads()) {
        list += list.empty() ? "[" : ",[";
        list.append(verdite::json_quote(pad.model)).append(",").append(verdite::json_quote(pad.name)).append("]");
    }
    return verdite::json_ok("plugpad", ",\"gamepads\":[" + list + "]");
}

std::string do_pad_gyro(verdite::AgentArgs args) {
    if (args.size() != 3)
        return verdite::json_error("padgyro <pitch rad/s> <yaw rad/s> <ms>");
    float rate[2];
    for (int i = 0; i < 2; ++i) {
        char *end = nullptr;
        rate[i] = std::strtof(args[static_cast<std::size_t>(i)].c_str(), &end);
        if (*end || !(rate[i] >= -40.0f && rate[i] <= 40.0f))
            return verdite::json_error("each rate must be -40..40 rad/s");
    }
    char *end = nullptr;
    const long hold = std::strtol(args[2].c_str(), &end, 10);
    if (*end || hold < 1 || hold > max_hold_ms)
        return verdite::json_error("ms must be 1..600000");
    if (!attach_virtual_pad())
        return verdite::json_error(std::string("no virtual gamepad: ") + SDL_GetError());
    gyro_stream = {{rate[0], rate[1], 0.0f}, host_clock_ns() + static_cast<std::uint64_t>(hold) * ns_per_ms};
    return verdite::json_ok("padgyro");
}

std::string do_equip(verdite::AgentArgs args) {
    char *end = nullptr;
    const long id = args.size() == 1 ? std::strtol(args[0].c_str(), &end, 10) : -1;
    if (args.size() != 1 || *end)
        return verdite::json_error("equip <weapon id>");
    if (const char *why = kf_game_equip_weapon(static_cast<int>(id)))
        return verdite::json_error(why);
    return verdite::json_ok("equip", ",\"bowDrawn\":" + std::to_string(kf_game_bow_drawn()));
}

std::string do_spell(verdite::AgentArgs args) {
    if (args.size() != 1)
        return verdite::json_error("spell <spell id>");
    char *end = nullptr;
    const long spell = std::strtol(args[0].c_str(), &end, 10);
    if (*end)
        return verdite::json_error("spell <spell id>");
    if (const char *why = kf_game_ready_spell(static_cast<int>(spell)))
        return verdite::json_error(why);
    return verdite::json_ok("spell");
}

std::string do_bow(verdite::AgentArgs) {
    return verdite::json_ok("bow", ",\"drawn\":" + std::to_string(kf_game_bow_drawn()));
}

std::string do_turbo(verdite::AgentArgs args) {
    if (args.size() != 1 || (args[0] != "on" && args[0] != "off"))
        return verdite::json_error("turbo <on|off>");
    host_set_turbo(args[0] == "on");
    return verdite::json_ok("turbo");
}

std::string do_rumble(verdite::AgentArgs) {
    const RumbleSeen seen = rumble_seen;
    rumble_seen = {};
    return verdite::json_ok("rumble", ",\"low\":" + std::to_string(seen.low) + ",\"high\":" +
                                          std::to_string(seen.high) + ",\"peakLow\":" + std::to_string(seen.peak_low) +
                                          ",\"peakHigh\":" + std::to_string(seen.peak_high) +
                                          ",\"requests\":" + std::to_string(seen.requests));
}

std::string do_click(verdite::AgentArgs args) {
    const char *usage = "click <left|right|wheelup|wheeldown> [ms]";
    if (args.empty() || args.size() > 2)
        return verdite::json_error(usage);
    if (args[0] == "wheelup" || args[0] == "wheeldown") {
        SDL_Event event{};
        event.type = SDL_EVENT_MOUSE_WHEEL;
        event.wheel.y = args[0] == "wheelup" ? 1.0f : -1.0f;
        event.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
        SDL_PushEvent(&event);
        return verdite::json_ok("click");
    }
    const Uint8 button = args[0] == "left" ? SDL_BUTTON_LEFT : args[0] == "right" ? SDL_BUTTON_RIGHT : 0;
    const int hold_ms = args.size() == 2 ? std::atoi(args[1].c_str()) : default_hold_ms;
    if (button == 0 || hold_ms <= 0)
        return verdite::json_error(usage);
    if (mouse_button_hold.button != 0)
        push_mouse_button(mouse_button_hold.button, false);
    push_mouse_button(button, true);
    mouse_button_hold = {button, held_until_ns(hold_ms)};
    return verdite::json_ok("click");
}

std::string do_point(verdite::AgentArgs args) {
    std::array<float, 2> at{};
    if (args.size() != at.size())
        return verdite::json_error("point <x> <y>");
    for (std::size_t i = 0; i < at.size(); ++i) {
        char *end = nullptr;
        at[i] = std::strtof(args[i].c_str(), &end);
        if (end == args[i].c_str() || *end || !std::isfinite(at[i]))
            return verdite::json_error("point <x> <y>, in the game's pixels");
    }
    host_point(at[0], at[1]);
    return verdite::json_ok("point");
}

std::string do_window(verdite::AgentArgs) {
    const HostWindow window = host_window();
    return verdite::json_ok("window", ",\"width\":" + std::to_string(window.width) +
                                          ",\"height\":" + std::to_string(window.height) +
                                          ",\"fullscreen\":" + (window.fullscreen ? "true" : "false") +
                                          ",\"borderless\":" + (window.borderless ? "true" : "false"));
}

std::string do_release(verdite::AgentArgs) {
    press = {};
    stick_hold = {};
    return verdite::json_ok("release");
}

void note_warp(int region, const char *why) {
    verdite::agent_note(why ? "{\"warp\":" + std::to_string(region) + ",\"error\":" + verdite::json_quote(why) + "}"
                            : "{\"warp\":" + std::to_string(region) + ",\"region\":" +
                                  std::to_string(kf_game_player().region) + "}");
}

std::string do_warp(verdite::AgentArgs args) {
    char *end = nullptr;
    const long region = args.size() == 1 ? std::strtol(args[0].c_str(), &end, 10) : -1;
    if (args.size() != 1 || *end || region < 0 || region >= KF_GAME_REGION_COUNT)
        return verdite::json_error("warp <region 0..7>");
    if (!in_area())
        return verdite::json_error("no area is loaded");
    if (!area_warp_request(static_cast<int>(region), note_warp))
        return verdite::json_error("no such region");
    return verdite::json_ok("warp", ",\"region\":" + std::to_string(region));
}

// The talkers or the pickups, as JSON.
std::string places_json(int (*find)(KfTalker *, int)) {
    std::array<KfTalker, 32> talkers{};
    const int count = find(talkers.data(), static_cast<int>(talkers.size()));
    std::string list;
    for (int i = 0; i < count; ++i) {
        const KfTalker &t = talkers[static_cast<std::size_t>(i)];
        list += (i ? "," : "") + std::string("{\"actor\":") + std::to_string(t.actor) + ",\"pos\":[" +
                std::to_string(t.x) + "," + std::to_string(t.y) + "," + std::to_string(t.z) + "]}";
    }
    return "[" + list + "]";
}

std::string do_npcs(verdite::AgentArgs) {
    return verdite::json_ok("npcs", ",\"npcs\":" + places_json(kf_game_find_talkers) +
                                        ",\"pickups\":" + places_json(kf_game_find_pickups) +
                                        ",\"saves\":" + places_json(kf_game_find_save_points));
}

std::string do_gold(verdite::AgentArgs) {
    std::array<KfGold, 32> piles{};
    const int count = kf_game_find_gold(piles.data(), static_cast<int>(piles.size()));
    std::string list;
    for (int i = 0; i < count; ++i) {
        const KfGold &pile = piles[static_cast<std::size_t>(i)];
        list += (i ? "," : "") + std::string("{\"object\":") + std::to_string(pile.object) +
                ",\"amount\":" + std::to_string(pile.amount) + ",\"shut\":" + (pile.shut ? "true" : "false") +
                ",\"pos\":[" + std::to_string(pile.x) + "," + std::to_string(pile.y) + "," + std::to_string(pile.z) + "]}";
    }
    return verdite::json_ok("gold", ",\"piles\":[" + list + "]");
}

std::string do_wound(verdite::AgentArgs args) {
    constexpr const char *usage = "wound <damage, 0 to only look>";
    if (args.size() != 1)
        return verdite::json_error(usage);
    char *end = nullptr;
    const long damage = std::strtol(args[0].c_str(), &end, 10);
    if (*end || damage < 0 || damage > 0xFFFF)
        return verdite::json_error(usage);
    const KfCreature creature = kf_game_wound_nearest(static_cast<int>(damage));
    if (creature.actor < 0)
        return verdite::json_error("no creature is awake");
    return verdite::json_ok("wound", ",\"actor\":" + std::to_string(creature.actor) + ",\"hp\":" +
                                         std::to_string(creature.hp) + ",\"pos\":[" + std::to_string(creature.x) + "," +
                                         std::to_string(creature.y) + "," + std::to_string(creature.z) + "]");
}

std::string do_focus(verdite::AgentArgs args) {
    if (args.size() != 1 || (args[0] != "on" && args[0] != "off"))
        return verdite::json_error("focus <on|off>");
    SDL_Event event{};
    event.type = args[0] == "on" ? SDL_EVENT_WINDOW_FOCUS_GAINED : SDL_EVENT_WINDOW_FOCUS_LOST;
    if (!SDL_PushEvent(&event))
        return verdite::json_error(SDL_GetError());
    return verdite::json_ok("focus");
}

// Exactly three whole numbers, or nothing.
std::optional<std::array<int, 3>> three_numbers(verdite::AgentArgs args) {
    std::array<int, 3> numbers{};
    if (args.size() != numbers.size())
        return std::nullopt;
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        char *end = nullptr;
        numbers[i] = static_cast<int>(std::strtol(args[i].c_str(), &end, 10));
        if (*end)
            return std::nullopt;
    }
    return numbers;
}

// Two whole numbers, the second 0 when left out.
std::optional<NumberPair> number_pair(verdite::AgentArgs args) {
    std::array<int, 2> numbers{};
    if (args.empty() || args.size() > numbers.size())
        return std::nullopt;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const char *end = args[i].data() + args[i].size();
        const auto read = std::from_chars(args[i].data(), end, numbers.at(i));
        if (read.ec != std::errc() || read.ptr != end || numbers.at(i) < 0)
            return std::nullopt;
    }
    return NumberPair{numbers[0], numbers[1]};
}

// main's shape: the nearest first, no more than a list's worth.
std::string things_json(KfThingKind kind, const KfGamePlayer &player, long radius) {
    constexpr std::size_t most_listed = 16;
    std::array<KfThing, KF_THING_CAPACITY> things{};
    const int count = kf_game_find_things(kind, things.data(), KF_THING_CAPACITY);
    std::vector<std::pair<double, KfThing>> within;
    within.reserve(static_cast<std::size_t>(count));
    int active = 0;
    for (const KfThing &thing : std::span(things).first(static_cast<std::size_t>(count))) {
        if (thing.active == 0)
            continue;
        ++active;
        const double distance =
            std::hypot(static_cast<double>(thing.x - player.x), static_cast<double>(thing.z - player.z));
        if (distance <= static_cast<double>(radius))
            within.emplace_back(distance, thing);
    }
    std::ranges::sort(within, {}, &std::pair<double, KfThing>::first);
    std::string items;
    for (const auto &[distance, thing] : std::span(within).first(std::min(within.size(), most_listed)))
        items += std::format("{}{{\"i\":{},\"pos\":[{},{},{}],\"dist\":{}}}", items.empty() ? "" : ",",
                             thing.index, thing.x, thing.y, thing.z, static_cast<long>(distance));
    return std::format("{{\"total\":{},\"within\":{},\"items\":[{}]}}", active, within.size(), items);
}

std::string do_nearby(verdite::AgentArgs args) {
    constexpr int default_radius = 8192, most_radius = 65536; // four tiles; 32
    const auto asked = args.empty() ? NumberPair{default_radius, 0} : number_pair(args).value_or(NumberPair{0, 0});
    if (args.size() > 1 || asked.first < 1 || asked.first > most_radius)
        return verdite::json_error("nearby [radius 1..65536]");
    if (!in_area())
        return verdite::json_error("no area is loaded");
    const KfGamePlayer player = kf_game_player();
    std::string fields = std::format(",\"radius\":{},\"pos\":[{},{},{}]", asked.first, player.x, player.y, player.z);
    constexpr std::array<std::pair<const char *, KfThingKind>, KF_THING_KIND_COUNT> lists = {
        {{"objects", KF_THING_OBJECT},
         {"entities", KF_THING_CREATURE},
         {"effects", KF_THING_EFFECT},
         {"sprites", KF_THING_PICTURE}}};
    for (const auto &[name, kind] : lists)
        fields += std::format(",\"{}\":{}", name, things_json(kind, player, asked.first));
    return verdite::json_ok("nearby", fields);
}

std::string do_pools(verdite::AgentArgs) {
    if (!in_area())
        return verdite::json_error("no area is loaded");
    const KfPools pools = kf_game_pools();
    const std::array<std::pair<const char *, KfPool>, 8> named = {{{"animations", pools.animations},
                                                                   {"heapBytes", pools.heap_bytes},
                                                                   {"modelBytes", pools.model_bytes},
                                                                   {"soundBanks", pools.sound_banks},
                                                                   {"voices", pools.voices},
                                                                   {"effects", pools.effects},
                                                                   {"packetBytes", pools.packet_bytes},
                                                                   {"discRequests", pools.disc_requests}}};
    std::string fields;
    for (const auto &[name, pool] : named)
        fields += std::format(",\"{}\":[{},{}]", name, pool.used, pool.room);
    return verdite::json_ok("pools", fields);
}

// How the last load went, once it has.
std::string save_load_answer() {
    switch (save_load.state) {
    case SaveLoad::State::none: return verdite::json_error("nothing was loaded: load <slot 1..3>");
    case SaveLoad::State::asked: return verdite::json_ok("load", ",\"pending\":true");
    case SaveLoad::State::refused: return verdite::json_error(save_load.why);
    case SaveLoad::State::done: break;
    }
    return verdite::json_ok("load", std::format(",\"slot\":{},\"area\":{}", save_load.slot, kf_game_player().region));
}

std::string do_load(verdite::AgentArgs args) {
    constexpr int slots = 3;
    if (args.empty())
        return save_load_answer();
    const auto asked = number_pair(args);
    if (!asked || args.size() != 1 || asked->first < 1 || asked->first > slots)
        return verdite::json_error("load [slot 1..3]");
    if (!in_area())
        return verdite::json_error("no area is loaded");
    save_load = {asked->first, SaveLoad::State::asked, {}};
    return save_load_answer();
}

std::string do_teleport(verdite::AgentArgs args) {
    const auto place = three_numbers(args);
    if (!place)
        return verdite::json_error("teleport <x> <z> <yaw>, whole numbers");
    if (const char *why = kf_game_teleport((*place)[0], (*place)[1], (*place)[2]))
        return verdite::json_error(why);
    return verdite::json_ok("teleport");
}

std::string do_sound_at(verdite::AgentArgs args) {
    const auto sound = three_numbers(args);
    if (!sound)
        return verdite::json_error("soundat <sound> <x> <z>, whole numbers");
    if (const char *why = kf_game_play_sound_at((*sound)[0], (*sound)[1], (*sound)[2]))
        return verdite::json_error(why);
    return verdite::json_ok("soundat");
}

std::string do_stop_music(verdite::AgentArgs) {
    kf_game_stop_music();
    return verdite::json_ok("stopmusic");
}

std::string do_crash(verdite::AgentArgs) {
    // For testing the crash report: a real fault, which every system reports, as a raised signal is not.
    __builtin_trap();
}

std::string do_give(verdite::AgentArgs args) {
    if (args.empty() || args.size() > 2)
        return verdite::json_error("give <item id> [count=1]");
    char *end = nullptr;
    const long item = std::strtol(args[0].c_str(), &end, 0);
    if (*end)
        return verdite::json_error("item must be a number");
    long count = 1;
    if (args.size() == 2) {
        count = std::strtol(args[1].c_str(), &end, 10);
        if (*end)
            return verdite::json_error("count must be a number");
    }
    if (const char *why = kf_game_set_item_count(static_cast<int>(item), static_cast<int>(count)))
        return verdite::json_error(why);
    return verdite::json_ok("give");
}

std::string do_message(verdite::AgentArgs args) {
    const auto wanted = number_pair(args);
    if (!wanted || args.size() != 2)
        return verdite::json_error("message <archive: 3 or 6> <entry>");
    message_request = wanted;
    return verdite::json_ok("message");
}

std::string do_notice(verdite::AgentArgs args) {
    const auto wanted = number_pair(args);
    if (!wanted)
        return verdite::json_error("notice <id> [amount]");
    if (const char *why = kf_game_show_notice(wanted->first, wanted->second))
        return verdite::json_error(why);
    return verdite::json_ok("notice");
}

std::string do_save_menu(verdite::AgentArgs) {
    if (!in_area())
        return verdite::json_error("no area is loaded");
    save_menu_request = true;
    return verdite::json_ok("savemenu");
}

std::string do_shop(verdite::AgentArgs args) {
    const auto kind = number_pair(args);
    if (!kind || args.size() != 1)
        return verdite::json_error("shop <kind 0..5>");
    shop_request = kind->first;
    return verdite::json_ok("shop");
}

std::string do_hold(verdite::AgentArgs args) {
    if (args.size() != 1)
        return verdite::json_error("hold <item id>");
    char *end = nullptr;
    const long item = std::strtol(args[0].c_str(), &end, 10);
    if (*end || item < 0 || item > 0xFF)
        return verdite::json_error("hold <item id>");
    hold_request = static_cast<int>(item);
    return verdite::json_ok("hold");
}

std::string do_kill(verdite::AgentArgs) {
    if (!in_area())
        return verdite::json_error("no area is loaded");
    kill_request = true;
    return verdite::json_ok("kill");
}

std::string do_snap(verdite::AgentArgs args) {
    if (args.size() != 1)
        return verdite::json_error("snap <path.ppm>");
    if (!host_write_picture(args[0].c_str()))
        return verdite::json_error("nothing is displayed, or " + args[0] + " cannot be written");
    return verdite::json_ok("snap", ",\"path\":" + verdite::json_quote(args[0]));
}

std::string do_option(verdite::AgentArgs args) {
    if (args.size() != 2)
        return verdite::json_error("option <key> <JSON value>, as settings.json has them");
    if (const auto problem = settings_change_key(args[0], args[1]))
        return verdite::json_error(*problem);
    return verdite::json_ok("option", ",\"key\":" + verdite::json_quote(args[0]));
}

// A state's place as the agent names it: "3" is a slot, "h12" a history entry.
std::optional<verdite::StatePlace> state_place(const std::string &name) {
    const bool history = !name.empty() && name[0] == 'h';
    const std::string digits = history ? name.substr(1) : name;
    char *end = nullptr;
    const long number = std::strtol(digits.c_str(), &end, 10);
    const long most = history ? 999999 : verdite::state_slot_count - 1;
    if (digits.empty() || *end || number < 0 || number > most)
        return std::nullopt;
    using Kind = verdite::StatePlace::Kind;
    return verdite::StatePlace{history ? Kind::history : Kind::slot, static_cast<int>(number)};
}

std::string do_save_state(verdite::AgentArgs args) {
    const auto place = args.size() == 1 ? state_place(args[0]) : std::nullopt;
    if (!place || place->kind != verdite::StatePlace::Kind::slot)
        return verdite::json_error("savestate <slot 0..9>");
    save_states_request_save(place->number);
    return verdite::json_ok("savestate");
}

std::string do_load_state(verdite::AgentArgs args) {
    const auto place = args.size() == 1 ? state_place(args[0]) : std::nullopt;
    if (!place)
        return verdite::json_error("loadstate <slot 0..9 | h<number>>");
    save_states_request_load(*place);
    return verdite::json_ok("loadstate");
}

std::string do_states(verdite::AgentArgs) {
    std::string list;
    const auto add = [&list](const std::string &name, verdite::StatePlace place) {
        if (const auto holds = save_states_describe(place))
            list += (list.empty() ? "" : ",") + verdite::json_quote(name) + ":" + verdite::json_quote(*holds);
    };
    for (int slot = 0; slot < verdite::state_slot_count; ++slot)
        add(std::to_string(slot), {verdite::StatePlace::Kind::slot, slot});
    for (const verdite::StatePlace &place : save_states_history())
        add("h" + std::to_string(place.number), place);
    return verdite::json_ok("states", ",\"message\":" + verdite::json_quote(save_states_last_message()) +
                                          ",\"states\":{" + list + "}");
}

std::string held_json(Held held) {
    return "[" + std::to_string(held.spell) + "," + std::to_string(held.item) + "]";
}

std::string hands_json() {
    const Loadout &loadout = shortcuts_loadout();
    const KfEquipped equipped = kf_game_equipped();
    const auto hand = [](const char *name, const Hand &of, int out) {
        return std::string(",\"") + name + "\":{\"slot\":" + std::to_string(of.out() + 1) + ",\"out\":" + std::to_string(out) +
               ",\"away\":" + std::to_string(of.away()) + "}";
    };
    std::string hotkeys;
    for (int i = 0; i < hotkey_count; ++i)
        hotkeys += (i ? "," : "") + held_json(loadout.held(i, {equipped.select.spell, equipped.select.item}));
    return hand("weapon", loadout.right, equipped.weapon) + hand("spell", loadout.left, equipped.spell) +
           ",\"hotkey\":" + std::to_string(loadout.current + 1) + ",\"hotkeys\":[" + hotkeys + "]";
}

// One of what Shortcuts keeps, set as "weapon <id>", "spell <id>" or "<hotkey 2..5> <spell> <item>".
bool put_in_hands(verdite::AgentArgs args) {
    Loadout loadout = shortcuts_loadout();
    std::array<int, 3> numbers{};
    for (std::size_t i = 0; i < args.size() && i < numbers.size(); ++i)
        numbers[i] = std::atoi(args[i].c_str());
    const auto id = [](int number) { return static_cast<u8>(std::clamp(number, 0, 255)); };
    if (args.size() == 2 && args[0] == "weapon")
        loadout.right = Hand(loadout.right.out(), id(numbers[1]));
    else if (args.size() == 2 && args[0] == "spell")
        loadout.left = Hand(loadout.left.out(), id(numbers[1]));
    else if (args.size() == 3 && numbers[0] >= 2 && numbers[0] <= hotkey_count)
        loadout.hotkeys[static_cast<std::size_t>(numbers[0] - 1)] = {id(numbers[1]), id(numbers[2])};
    else
        return false;
    shortcuts_put(loadout);
    return true;
}

std::string do_hands(verdite::AgentArgs args) {
    constexpr std::array<std::string_view, static_cast<std::size_t>(ShortcutPress::count)> presses = {
        "weapon", "spell", "next", "previous", "use"};
    if (!in_area())
        return verdite::json_error("not in an area");
    if (args.empty())
        return verdite::json_ok("hands", hands_json());
    const auto press_named = std::ranges::find(presses, args[0]);
    if (args.size() == 1 && press_named != presses.end())
        shortcuts_press(static_cast<ShortcutPress>(press_named - presses.begin()));
    else if (args[0] != "put" || !put_in_hands(args.subspan(1)))
        return verdite::json_error("hands [weapon|spell|next|previous|use] | hands put weapon|spell <id> | hands put <hotkey 2..5> <spell> <item>");
    return verdite::json_ok("hands", hands_json());
}

std::string do_quit(verdite::AgentArgs) {
    quit_requested = true;
    return verdite::json_ok("quit");
}
} // namespace

void agent_start() {
    verdite::AgentConfig config;
    config.tag = "KF2";
    config.port = verdite::agent_port_from(std::getenv("KF_SHELL"), default_port);
    config.beacon = verdite::agent_switch_from(std::getenv("KF_AGENT"));
    config.snapshot = snapshot;
    if (!config.port && !config.beacon)
        return;
    std::string buttons;
    for (const auto &entry : button_names)
        buttons += (buttons.empty() ? "" : " ") + std::string(entry.name);
    std::vector<verdite::AgentCommand> commands = {
        {"state", "state - the player and region as JSON", do_state},
        {"press", "press <button>[+<button>...] [holdMs=150] - hold pad buttons, replacing the last press: " + buttons, do_press},
        {"stick", "stick <leftX> <leftY> <rightX> <rightY> [holdMs=150] - hold the analog sticks, -1..1, right and down positive", do_stick},
        {"key", "key [shift+]<SDL key name> [holdMs=150] - press a keyboard key through the window's events, as a person would", do_key},
        {"padbutton", "padbutton <SDL gamepad button or trigger name> [holdMs=150] - press a button of a virtual gamepad, as a person would", do_pad_button},
        {"plugpad", "plugpad <name> [dualsense] - plug in another virtual gamepad, which nothing presses, one SDL takes for a DualSense if asked, and list them as [model, name] (testing)", do_plug_pad},
        {"padgyro", "padgyro <pitch rad/s> <yaw rad/s> <ms> - turn the virtual gamepad's gyroscope", do_pad_gyro},
        {"equip", "equip <weapon id> - equip a weapon the player holds (testing)", do_equip},
        {"spell", "spell <spell id> - put a spell on the cast button, with the magic and the charge for it (testing)", do_spell},
        {"bow", "bow - whether a bow is drawn (testing)", do_bow},
        {"turbo", "turbo <on|off> - run the game as fast as it goes, not by the clock (testing)", do_turbo},
        {"rumble", "rumble - the virtual gamepad's rumble: the last asked, the strongest since the last rumble", do_rumble},
        {"click", "click <left|right|wheelup|wheeldown> [ms] - a mouse click, held for ms, or a wheel notch, as SDL events", do_click},
        {"point", "point <x> <y> - move the mouse to a place in the picture, in the game's pixels (320x240), as an SDL event; click clicks there", do_point},
        {"mouse", "mouse <dx> <dy> - move the mouse for mouse look, in pixels, right and down positive", do_mouse},
        {"release", "release - let go of the pressed buttons and the sticks", do_release},
        {"warp", "warp <region 0..7> - load a region as the menu's load does, standing among its objects, before the next update", do_warp},
        {"npcs", "npcs - the actors with a talk script and the items lying to pick up, with their positions (testing)", do_npcs},
        {"nearby", "nearby [radius=8192] - what is within radius units of the player, the nearest first, 16 of each table: objects, entities (creatures and people), effects, sprites", do_nearby},
        {"pools", "pools - how full the game's fixed pools are, each [used, room]; what asks a full one is not drawn or heard (testing)", do_pools},
        {"load", "load [slot 1..3] - load a save from the memory card before the next update, as the menu does; load alone says how it went", do_load},
        {"gold", "gold - the area's gold: each pile's amount and place, and whether a chest still shuts it away (testing)", do_gold},
        {"wound", "wound <damage> - take damage off the nearest live creature's HP, never the last; 0 only looks (testing)", do_wound},
        {"focus", "focus <on|off> - the window gains or loses the desktop's focus, as an SDL event", do_focus},
        {"teleport", "teleport <x> <z> <yaw> - move the player there, facing yaw (testing)", do_teleport},
        {"soundat", "soundat <sound 0..254> <x> <z> - play a sound effect as one from there is, at the player's height (testing)", do_sound_at},
        {"stopmusic", "stopmusic - stop the area's music until the next area (testing)", do_stop_music},
        {"crash", "crash - die of an illegal instruction now, to test the crash report", do_crash},
        {"give", "give <item id> [count=1] - set how many of an item the player holds (testing)", do_give},
        {"message", "message <archive> <entry> - show a sign (6, ITEM.T) or a line of dialogue (3, TALK.T) before the next update; a press closes it (testing)", do_message},
        {"notice", "notice <id> [amount] - show a short message in play, 0 to 35; 21 is GOLD, with the amount (testing)", do_notice},
        {"savemenu", "savemenu - open the memory card save menu before the next update, as using a save point does; drive it with press", do_save_menu},
        {"shop", "shop <kind 0..5> - open a shop before the next update, as its keeper does after talking; drive it with press (testing)", do_shop},
        {"hold", "hold <item id> - hold an item up as a pickup does, before the next update; cross takes it (testing)", do_hold},
        {"hands", "hands [weapon|spell|next|previous|use] - what Shortcuts holds, or one of its presses; hands put weapon|spell <id> or put <hotkey 2..5> <spell> <item> fills a place, 255 for none (testing)", do_hands},
        {"savestate", "savestate <slot 0..9> - make a save state between updates, as F2 does", do_save_state},
        {"loadstate", "loadstate <slot 0..9 | h<number>> - load a slot, or an entry of the history, as F4 does", do_load_state},
        {"states", "states - the last save state message, and what each slot and history entry holds", do_states},
        {"kill", "kill - the player dies before the next update, as a hit taking the last HP kills", do_kill},
        {"snap", "snap <path.ppm> - write the picture on display, as drawn, with no spaces in the path", do_snap},
        {"window", "window - the window's size in pixels and whether it covers the screen", do_window},
        {"option", "option <key> <JSON value> - change an option as settings.json has it (display.aspect \"16:9\"), live and saved", do_option},
        {"quit", "quit - exit the game", do_quit},
    };
    for (verdite::AgentCommand &command : debug_commands())
        commands.push_back(std::move(command));
    for (verdite::AgentCommand &command : interface_commands())
        commands.push_back(std::move(command));
    for (verdite::AgentCommand &command : profiler_commands())
        commands.push_back(std::move(command));
    for (verdite::AgentCommand &command : flash_recorder_commands())
        commands.push_back(std::move(command));
    verdite::agent_start(config, std::move(commands));
}

void agent_note_program() { game_updating = false; }

void agent_poll() {
    if (!verdite::agent_active())
        return;
    const ProfileScope scope(ProfileSpot::agent);
    verdite::agent_poll();
    if (virtual_pad && gyro_stream.until_ns != 0) {
        const bool streaming = host_clock_ns() < gyro_stream.until_ns;
        const float still[3] = {};
        SDL_SendJoystickVirtualSensorData(virtual_pad, SDL_SENSOR_GYRO, SDL_GetTicksNS(),
                                          streaming ? gyro_stream.rates : still, 3);
        if (!streaming)
            gyro_stream = {};
    }
    if (mouse_button_hold.button != 0 && SDL_GetTicksNS() >= mouse_button_hold.until_ns) {
        push_mouse_button(mouse_button_hold.button, false);
        mouse_button_hold = {};
    }
    if (pad_button_hold && SDL_GetTicksNS() >= pad_button_hold->until_ns) {
        set_pad_control(pad_button_hold->control, false);
        pad_button_hold.reset();
    }
    if (key_hold.key != SDLK_UNKNOWN && SDL_GetTicksNS() >= key_hold.until_ns)
        release_key_hold();
    if (quit_requested) {
        // Let the client thread send the reply first.
        SDL_Delay(100);
        host_shutdown();
        std::exit(0);
    }
}

u32 agent_buttons() {
    return press.buttons && host_clock_ns() < press.until_ns ? press.buttons : 0;
}

std::optional<RawSticks> agent_sticks() {
    if (host_clock_ns() >= stick_hold.until_ns)
        return std::nullopt;
    return stick_hold.sticks;
}
} // namespace kf

extern "C" void kf_hook_game_between_updates(void) {
    const kf::ProfileScope scope(kf::ProfileSpot::between_updates);
    // First: a load replaces the game, and what follows must see the loaded one.
    kf::save_states_between_updates();
    kf::game_updating = true;
    kf::crash_report_note_player(kf_game_player());
    // Creatures that ignore the player do not keep turning at them either.
    kf_game_enemy_track(kf::debug_switch_on(kf::DebugSwitch::peaceful) ? 0 : kf::enemy_track_speed());
    kf::bow_rumble_between_updates();
    kf::fuzz_between_updates();
    kf::death_reload_between_updates();
    if (kf::hold_request) {
        const int item = *kf::hold_request;
        kf::hold_request.reset();
        const char *why = kf_game_hold_item(item);
        verdite::agent_note(why ? "{\"hold\":\"refused\",\"error\":" + verdite::json_quote(why) + "}"
                                : "{\"hold\":\"put away\"}");
    }
    if (kf::save_load.state == kf::SaveLoad::State::asked) {
        const char *why = kf_game_load_save(kf::save_load.slot);
        kf::save_load.state = why ? kf::SaveLoad::State::refused : kf::SaveLoad::State::done;
        kf::save_load.why = why ? why : "";
    }
    if (kf::kill_request) {
        kf::kill_request = false;
        const char *why = kf_game_kill_player();
        verdite::agent_note(why ? "{\"kill\":\"refused\",\"error\":" + verdite::json_quote(why) + "}"
                                : "{\"kill\":\"done\"}");
    }
    kf::map_key_between_updates();
    if (kf::message_request) {
        const kf::NumberPair message = *kf::message_request;
        kf::message_request.reset();
        if (const char *why = kf_game_show_message(message.first, message.second))
            verdite::agent_note("{\"message\":\"refused\",\"error\":" + verdite::json_quote(why) + "}");
    }
    if (kf::save_menu_request) {
        kf::save_menu_request = false;
        const char *why = kf_game_open_save_menu();
        verdite::agent_note(why ? "{\"savemenu\":\"closed\",\"error\":" + verdite::json_quote(why) + "}"
                                : "{\"savemenu\":\"closed\"}");
    }
    if (kf::shop_request) {
        const int kind = *kf::shop_request;
        kf::shop_request.reset();
        const char *why = kf_game_open_shop(kind);
        verdite::agent_note(why ? "{\"shop\":\"closed\",\"error\":" + verdite::json_quote(why) + "}"
                                : "{\"shop\":\"closed\"}");
    }
    kf::area_warp_between_updates();
}
