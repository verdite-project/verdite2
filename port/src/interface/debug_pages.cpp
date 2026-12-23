#include "debug_pages.h"

#include "rml.h"

#include <kf/platform/debug_tools.h>
#include <kf/platform/game_bridge.h>
#include <kf/platform/interface.h>
#include <kf/platform/settings.h>

#include <verdite/rml_text.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace kf {
namespace {
using verdite::rml_escaped;
constexpr double view_turn = 4096;

// ---- Tips: main's words
// -----------------------------------------------------------------------------------------------
struct Tip {
    std::string_view id, text;
};
constexpr auto tips = std::to_array<Tip>({
    {"noclip", "Fly through walls, with the body coming along. Forward goes where the camera is looking, pitch "
               "included. Your own walk keys or the left stick move; Space and Left Ctrl, or the pad's R1 and L1, go "
               "up and down; Left Shift or L3 is fast. F3 toggles it."},
    {"entry", "Back to where noclip was switched on: the undo for a flight that went too far."},
    {"speed_per_s", "Units a second, the same whatever the frame rate. Walking is about 4,000 a second."},
    {"invert_rise", "Swaps the keys for up and down."},
    {"cinematic", "Eases the flight and the turn: the velocity builds up and coasts down, and the view trails where "
                  "you are looking. For filming a flythrough. V, or a DualSense's mute key, is film mode: this, "
                  "enemies ignoring you and noclip, together."},
    {"glide_s", "Seconds to about two thirds of the speed you asked for, and the same again coasting back down."},
    {"trail_s", "How far the camera trails the stick or the mouse. The turn never loses ground: it arrives late, not "
                "short."},
    {"invincible", "No hit, fall or crushing takes HP or kills you. The hit reaction still plays."},
    {"infinite_mp", "MP is held at its most."},
    {"peaceful", "Every creature behaves as if you were across the map. They still appear, animate, block you and "
                 "take damage. One already mid-swing can still finish it."},
    {"speed", "Scales the walk and the turn before the game's own movement reads them, so collision and animation "
              "still run. Ignored in noclip, which has its own speed."},
    {"levelup", "The game's own level-up: the level, both maxima, both base attributes and the next level's threshold "
                "all move by the game's table. Experience is topped up first."},
    {"recalculate", "The game's own rework of STR POWER, MAG POWER and the ratings from your equipment. Press it "
                    "after editing a base attribute to see the change at once."},
    {"lock_ratings", "Puts all of them back after every rework. The base attributes are the honest way to change "
                     "these."},
    {"giveall", "One of every item you do not already have, by the game's own give."},
    {"clearitems", "Every count to zero. What you are wearing stays on."},
    {"give", "One more, by the game's own give, which is what a chest calls. It refuses at 99."},
    {"item", "The count itself. Zero is how the game says you do not hold it."},
    {"snap", "Puts you on the ground where you are: the way out of a flight that ended inside a wall."},
    {"region", "The game's own area load, as a save's is. You land where the area begins."},
    {"stat.experience", "Capped at 999999 by the game's own level-up."},
    {"stat.curse", "Also costs 20 STR POWER while it is set."},
});

// ---- Numbers
// ----------------------------------------------------------------------------------------------------------
void change_option(const std::function<void(DebugOptions &)> &change) {
    if (const auto problem = settings_change([&change](Settings &s) { change(s.debug); }))
        interface_notice("The change was not saved: " + *problem);
}

struct OptionNumber {
    std::string_view id;
    float &(*field)(DebugOptions &);
    double least, most, step;
    const char *format;
};
constexpr std::array<OptionNumber, 5> option_numbers = {{
    {"speed_per_s", [](DebugOptions &o) -> float & { return o.flight.speed_per_s; }, 20, 8000, 250, "%.0f units/s"},
    {"fast_multiplier", [](DebugOptions &o) -> float & { return o.flight.fast_multiplier; }, 1, 10, 0.5, "x%.1f"},
    {"glide_s", [](DebugOptions &o) -> float & { return o.flight.glide_s; }, 0.05, 2, 0.05, "%.2f s"},
    {"trail_s", [](DebugOptions &o) -> float & { return o.flight.trail_s; }, 0.05, 2, 0.05, "%.2f s"},
    {"speed_multiplier", [](DebugOptions &o) -> float & { return o.speed_multiplier; }, 0.25, 8, 0.25, "x%.2f"},
}};

struct OptionToggle {
    std::string_view id;
    bool &(*field)(DebugOptions &);
};
constexpr std::array<OptionToggle, 3> option_toggles = {{
    {"invert_rise", [](DebugOptions &o) -> bool & { return o.flight.invert_rise; }},
    {"invert_strafe", [](DebugOptions &o) -> bool & { return o.flight.invert_strafe; }},
    {"hotkeys", [](DebugOptions &o) -> bool & { return o.hotkeys; }},
}};

// "item.12" as 12, if the id has that prefix and a number under limit.
std::optional<int> numbered(std::string_view id, std::string_view prefix, int limit) {
    if (!id.starts_with(prefix))
        return std::nullopt;
    id.remove_prefix(prefix.size());
    int number = 0;
    const auto read = std::from_chars(id.data(), id.data() + id.size(), number);
    const bool whole = read.ec == std::errc{} && read.ptr == id.data() + id.size();
    return whole && number >= 0 && number < limit ? std::optional(number) : std::nullopt;
}

const DebugStat *stat_named(std::string_view id) {
    constexpr std::string_view prefix = "stat.";
    if (!id.starts_with(prefix))
        return nullptr;
    const auto stats = debug_stats();
    const auto found =
        std::ranges::find(stats, id.substr(prefix.size()), [](const DebugStat &s) { return std::string_view(s.key); });
    return found != stats.end() ? &*found : nullptr;
}

DebugNumber field_number(int &field, double least, double most, double step) {
    return {static_cast<double>(field),
            least,
            most,
            step,
            "%.0f",
            [&field](double value) { field = static_cast<int>(value); }};
}

// ---- Pieces of a page
// -------------------------------------------------------------------------------------------------
std::string tipped(std::string_view id) {
    return debug_tip(id).empty() ? "" : " data-hover=\"tip\" data-value=\"" + rml_escaped(id) + "\"";
}

std::string printed(double value, const char *format) {
    std::array<char, 48> text{};
    std::snprintf(text.data(), text.size(), format, value);
    return text.data();
}

std::string paragraph(std::string_view text) { return rml::text("p", text); }
std::string warning(std::string_view text) { return rml::text("p", text, "warning"); }
std::string line(const std::string &controls) { return "<line>" + controls + "</line>"; }

std::string check(std::string_view action, std::string_view id, std::string_view label, bool on) {
    return "<line" + tipped(id) + "><check class=\"" + (on ? "on" : "") + "\"" + rml::pressed(action, id) + "><box/>" +
           rml_escaped(label) + "</check></line>";
}
std::string switch_check(DebugSwitch which) {
    return check("switch", debug_switch_name(which), debug_switch_label(which), debug_switch_on(which));
}
std::string option_check(std::string_view id, std::string_view label) {
    DebugOptions options = settings().debug;
    const auto found = std::ranges::find(option_toggles, id, &OptionToggle::id);
    return check("option", id, label, found != option_toggles.end() && found->field(options));
}

// "- 12 +", the number to be typed over when pressed.
std::string stepped_number(std::string_view id, DebugPanelState state) {
    const auto number = debug_number(id, state);
    if (!number)
        return {};
    if (state.typing == id)
        return "<input type=\"text\" id=\"typed\" class=\"typed\" maxlength=\"12\" data-enter=\"typed\" value=\"" +
               printed(number->value, number->step < 1 ? "%.2f" : "%.0f") + "\"/>";
    return rml::button("less", id, "-") + "<amount" + rml::pressed("type", id) + ">" +
           rml_escaped(printed(number->value, number->format)) + "</amount>" + rml::button("more", id, "+");
}
std::string number_line(std::string_view id, std::string_view label, const DebugPanelState &state) {
    return "<line" + tipped(id) + ">" + rml::text("name", label) + stepped_number(id, state) + "</line>";
}

std::string button(std::string_view id, std::string_view label) {
    return "<span" + tipped(id) + ">" + rml::button("do", id, label) + "</span>";
}

std::string fact(std::string_view label, std::string_view value) {
    return line(rml::text("name", label) + rml::text("fact", value));
}
std::string fact(std::string_view label, int value) { return fact(label, std::to_string(value)); }

bool is_open(std::string_view heading, const DebugPanelState &state) { return state.folded_open.contains(heading); }
std::string fold(std::string_view heading, std::string_view label, bool open) {
    return "<h2 class=\"fold\"" + rml::pressed("fold", heading) + ">" + (open ? "- " : "+ ") + rml_escaped(label) +
           "</h2>";
}

// ---- The pages
// --------------------------------------------------------------------------------------------------------
std::string cheats_page(const DebugPanelState &state) {
    std::string out = switch_check(DebugSwitch::noclip);
    if (debug_switch_on(DebugSwitch::noclip)) {
        out += "<inset>";
        out += warning("Stay inside the area you are in: past its edge there is nothing to stand on. The Warp page "
                       "changes area.");
        out += line(rml::text("name", "Entered at " + debug_entry_text()) + button("entry", "Go back"));
        out += number_line("speed_per_s", "Speed", state) + number_line("fast_multiplier", "Fast multiplier", state);
        out += option_check("invert_rise", "Invert up/down") + option_check("invert_strafe", "Invert strafe");
        out += switch_check(DebugSwitch::cinematic);
        if (debug_switch_on(DebugSwitch::cinematic))
            out += number_line("glide_s", "Move smoothing", state) + number_line("trail_s", "Look smoothing", state);
        out += "</inset>";
    }
    out += switch_check(DebugSwitch::invincible);
    out += switch_check(DebugSwitch::infinite_mp);
    out += switch_check(DebugSwitch::peaceful);
    out += switch_check(DebugSwitch::speed);
    if (debug_switch_on(DebugSwitch::speed))
        out += "<inset>" + number_line("speed_multiplier", "Multiplier", state) + "</inset>";
    return out;
}

std::string stats_in(std::string_view group, const DebugPanelState &state) {
    std::string out;
    for (const DebugStat &stat : debug_stats())
        if (stat.group == group)
            out += number_line("stat." + std::string(stat.key), stat.name, state);
    return out;
}

std::string attributes_page(const DebugPanelState &state) {
    std::string out = paragraph("Everything here writes the game's own state, so it is saved with your character and "
                                "it takes effect immediately.");
    out += line(button("heal", "Full heal") + button("cure", "Cure conditions") + button("levelup", "Level up") +
                button("recalculate", "Recalculate"));
    out += fold("Character", "Character", is_open("Character", state));
    if (is_open("Character", state)) {
        out += stats_in("Progress", state) + stats_in("Vitals", state) + stats_in("Base attributes", state);
        out +=
            paragraph("Base strength and base magic are the real attributes: raising one is what makes you stronger "
                      "for good. The POWER numbers below are these plus your equipment, and the game rewrites them.");
    }
    out += fold("Condition", "Condition", is_open("Condition", state));
    if (is_open("Condition", state))
        out += paragraph("The five timers behind CONDITION on the status screen, which reads GOOD when all of them are "
                         "zero.") +
               stats_in("Conditions", state);
    out += fold("Ratings", "Combat ratings", is_open("Ratings", state));
    if (is_open("Ratings", state)) {
        out += warning("The game works these out again from your equipment at every equip, item used, load and level "
                       "up, so a number typed here lasts seconds unless you hold it.");
        out += switch_check(DebugSwitch::lock_ratings);
        for (const char *group : {"Power", "Offense", "Defense"})
            out += rml::text("h3", group) + stats_in(group, state);
    }
    return out;
}

std::string upper(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

int items_held() {
    int held = 0;
    for (int item = 0; item < KF_ITEM_COUNT; ++item)
        held += kf_game_debug_item_count(item) != 0 ? 1 : 0;
    return held;
}

std::string items_page(const DebugPanelState &state) {
    std::string out =
        line(rml::text("name", std::to_string(items_held()) + " of " + std::to_string(KF_ITEM_COUNT) + " items held") +
             button("giveall", "Give one of each") + button("clearitems", "Clear all"));
    const std::string needle = upper(state.item_search);
    const bool narrowed = !needle.empty() || state.held_items_only;
    const std::vector<std::string> &names = debug_item_names();
    for (const ItemCategory &category : debug_item_categories()) {
        std::vector<int> shown;
        for (int item = category.first; item <= category.last; ++item)
            if ((!state.held_items_only || kf_game_debug_item_count(item) != 0) &&
                upper(names[static_cast<std::size_t>(item)]).find(needle) != std::string::npos)
                shown.push_back(item);
        if (shown.empty())
            continue;
        const std::string heading = "items." + std::to_string(category.first);
        const bool open = narrowed || is_open(heading, state); // a search has already chosen
        out += fold(heading,
                    category.label + " (" + std::to_string(category.first) + "-" + std::to_string(category.last) + ")",
                    open);
        if (!open)
            continue;
        for (const int item : shown) {
            const std::string number = std::to_string(item);
            const bool held = kf_game_debug_item_count(item) != 0;
            out += std::string("<line class=\"") + (held ? "" : "dim") + "\">" +
                   rml::text("name", number + "  " + names[static_cast<std::size_t>(item)]) + "<span" + tipped("item") +
                   ">" + stepped_number("item." + number, state) + "</span><span" + tipped("give") + ">" +
                   rml::button("do", "give." + number, "Give") + "</span></line>";
        }
    }
    return out;
}

std::string warp_page(const DebugPanelState &state) {
    std::string out = paragraph("Bookmarks are position and view angle only. They carry no area, so restoring one "
                                "taken elsewhere puts you at those coordinates in the area you are actually in.");
    const Bookmarks &bookmarks = debug_bookmarks();
    for (std::size_t i = 0; i < bookmarks.size(); ++i) {
        const std::string slot = std::to_string(i);
        const auto &kept = bookmarks[i];
        const std::string where =
            kept ? std::to_string(kept->x) + ", " + std::to_string(kept->y) + ", " + std::to_string(kept->z) : "empty";
        out +=
            line(rml::text("name", std::to_string(i + 1) + ": " + where) + rml::button("do", "save." + slot, "Save") +
                 (kept ? rml::button("do", "restore." + slot, "Go") + rml::button("do", "clear." + slot, "Clear")
                       : rml::button_off("Go") + rml::button_off("Clear")));
    }
    out += rml::text("h2", "Coordinates") + number_line("at.x", "X", state) + number_line("at.y", "Y (height)", state) +
           number_line("at.z", "Z", state);
    out +=
        line(button("moveto", "Go to coordinates") + button("read", "Read current") + button("snap", "Snap to floor"));
    out += rml::text("h2", "Area") + fact("Now in area", kf_game_player().region) +
           number_line("region", "Go to area", state) + line(button("warp", "Warp to area"));
    return out;
}

// As main shows it: the buttons are its bits.
std::string pad_word(int pad) {
    std::array<char, 16> text{};
    std::snprintf(text.data(), text.size(), "0x%04X", static_cast<unsigned>(pad) & 0xFFFFu);
    return text.data();
}

std::string angle(int units) {
    return std::to_string(units) + " (" + printed(units * 360.0 / view_turn, "%.1f") + " deg)";
}

std::string state_page() {
    const KfGamePlayer player = kf_game_player();
    const KfDebugPlace place = kf_game_debug_place();
    const KfDebugEngine engine = kf_game_debug_engine();
    const auto stat = [](KfStat which) { return std::to_string(kf_game_debug_stat(which)); };
    std::string out = rml::text("h2", "Position") + fact("X", place.x) + fact("Y", place.y) + fact("Z", place.z);
    out += rml::text("h2", "View") + fact("Yaw, more turning left", angle(place.yaw)) +
           fact("Pitch, more looking down", angle(place.pitch)) + fact("Roll", place.roll);
    out += rml::text("h2", "Character") + fact("HP", stat(KF_STAT_HP) + " / " + stat(KF_STAT_MAX_HP)) +
           fact("MP", stat(KF_STAT_MP) + " / " + stat(KF_STAT_MAX_MP)) + fact("Level", stat(KF_STAT_LEVEL)) +
           fact("Experience", stat(KF_STAT_EXPERIENCE));
    const bool dead = kf_game_debug_player_dead() != 0;
    out += rml::text("h2", "Engine") + fact("Action state", std::to_string(engine.reaction) + (dead ? " (dead)" : "")) +
           fact("Area", player.region) + fact("Save slot", engine.save_slot) + fact("Walk speed", engine.walk_limit) +
           fact("Turn rate", engine.turn_limit) + fact("Pad word", pad_word(engine.pad));
    if (dead)
        out += fact("Death frame", engine.death_frame);
    out += rml::text("h2", "Velocities") + fact("Forward", engine.forward) + fact("Strafe", engine.strafe) +
           fact("Turn", engine.turn) + fact("Pitch", engine.pitch);
    return out;
}

struct KeyRow {
    const char *key, *does;
};
constexpr std::array<KeyRow, 9> key_rows = {{
    {"Shift+F2", "this panel"},
    {"F3", "noclip"},
    {"Shift+F4", "invincibility"},
    {"F5 / F6", "save / go to bookmark 1"},
    {"F7", "snap to the floor"},
    {"Shift+F8", "back to where noclip was switched on"},
    {"V", "film mode: cinematic camera, enemies ignore you and noclip, together"},
    {"Space / Left Ctrl", "fly up / down"},
    {"Left Shift", "fly fast (hold)"},
}};
constexpr std::array<KeyRow, 4> pad_rows = {{
    {"Mute / Share", "film mode"},
    {"Left stick", "fly forward and strafe"},
    {"R1 / L1", "fly up / down"},
    {"L3", "fly fast (hold)"},
}};

std::string keys_page() {
    std::string out = option_check("hotkeys", "Hotkeys enabled");
    for (const KeyRow &row : key_rows)
        out += fact(row.key, row.does);
    out += rml::text("h2", "On a pad");
    for (const KeyRow &row : pad_rows)
        out += fact(row.key, row.does);
    return out;
}

// ---- What a button does
// -----------------------------------------------------------------------------------------------
struct Button {
    std::string_view id;
    void (*run)(DebugPanelState &);
};
constexpr auto buttons = std::to_array<Button>({
    {"entry", [](DebugPanelState &) { debug_return_to_entry(); }},
    {"heal", [](DebugPanelState &) { debug_full_heal(); }},
    {"cure", [](DebugPanelState &) { debug_cure_conditions(); }},
    {"levelup", [](DebugPanelState &) { debug_level_up(1); }},
    {"recalculate", [](DebugPanelState &) { debug_recalculate(); }},
    {"giveall", [](DebugPanelState &) { debug_give_all_items(); }},
    {"clearitems", [](DebugPanelState &) { debug_clear_items(); }},
    {"moveto", [](DebugPanelState &s) { debug_move_to(s.x, s.y, s.z); }},
    {"read",
     [](DebugPanelState &s) {
         const KfGamePlayer player = kf_game_player();
         s.x = player.x, s.y = player.y, s.z = player.z;
     }},
    {"snap", [](DebugPanelState &) { debug_snap_to_floor(); }},
    {"warp", [](DebugPanelState &s) { debug_warp(s.region); }},
});

bool press_button(std::string_view id, DebugPanelState &state) {
    if (const auto found = std::ranges::find(buttons, id, &Button::id); found != buttons.end()) {
        found->run(state);
        return true;
    }
    if (const auto item = numbered(id, "give.", KF_ITEM_COUNT)) {
        debug_give_item(*item, 1);
        return true;
    }
    struct SlotButton {
        std::string_view prefix;
        void (*run)(int slot);
    };
    constexpr std::array<SlotButton, 3> on_slots = {
        {{"save.", debug_save_bookmark}, {"restore.", debug_restore_bookmark}, {"clear.", debug_clear_bookmark}}};
    for (const SlotButton &each : on_slots)
        if (const auto slot = numbered(id, each.prefix, bookmark_count)) {
            each.run(*slot);
            return true;
        }
    return false;
}

bool turn_switch(std::string_view name) {
    for (int i = 0; i < static_cast<int>(DebugSwitch::count); ++i)
        if (const auto which = static_cast<DebugSwitch>(i); name == debug_switch_name(which)) {
            debug_set_switch(which, !debug_switch_on(which));
            return true;
        }
    return false;
}

bool turn_option(std::string_view id) {
    const auto found = std::ranges::find(option_toggles, id, &OptionToggle::id);
    if (found == option_toggles.end())
        return false;
    change_option([found](DebugOptions &options) { found->field(options) = !found->field(options); });
    return true;
}
} // namespace

const char *debug_page_name(DebugPage page) {
    constexpr std::array<const char *, static_cast<std::size_t>(DebugPage::count)> names = {
        "Cheats", "Attributes", "Items", "Warp", "State", "Keys"};
    return names.at(static_cast<std::size_t>(page));
}

std::string debug_page_rml(DebugPage page, const DebugPanelState &state) {
    if (page != DebugPage::keys && !kf_game_player().in_area)
        return paragraph(
            "No area running. Load a save or start a game: there is nothing to read or change until then.");
    switch (page) {
    case DebugPage::cheats:
        return cheats_page(state);
    case DebugPage::attributes:
        return attributes_page(state);
    case DebugPage::items:
        return items_page(state);
    case DebugPage::warp:
        return warp_page(state);
    case DebugPage::state:
        return state_page();
    case DebugPage::keys:
        return keys_page();
    case DebugPage::count:
        break;
    }
    return {};
}

std::optional<DebugNumber> debug_number(std::string_view id, DebugPanelState &state) {
    if (const auto found = std::ranges::find(option_numbers, id, &OptionNumber::id); found != option_numbers.end()) {
        DebugOptions options = settings().debug;
        return DebugNumber{found->field(options),
                           found->least,
                           found->most,
                           found->step,
                           found->format,
                           [field = found->field](double value) {
                               change_option([=](DebugOptions &o) { field(o) = static_cast<float>(value); });
                           }};
    }
    constexpr double field_most = 0x7FFFFFFF; // each field has its own range, which the game's side keeps to
    if (const DebugStat *stat = stat_named(id))
        return DebugNumber{static_cast<double>(kf_game_debug_stat(stat->stat)),
                           -0x8000,
                           field_most,
                           1,
                           "%.0f",
                           [which = stat->stat](double value) { debug_set_stat(which, static_cast<int>(value)); }};
    if (const auto item = numbered(id, "item.", KF_ITEM_COUNT))
        return DebugNumber{
            static_cast<double>(kf_game_debug_item_count(*item)), 0, 255, 1, "%.0f", [item = *item](double value) {
                debug_set_item_count(item, static_cast<int>(value));
            }};
    constexpr double map_most = 10000000, nudge = 100;
    if (id == "at.x")
        return field_number(state.x, -map_most, map_most, nudge);
    if (id == "at.y")
        return field_number(state.y, -map_most, map_most, nudge);
    if (id == "at.z")
        return field_number(state.z, -map_most, map_most, nudge);
    if (id == "region")
        return field_number(state.region, 0, KF_GAME_REGION_COUNT - 1, 1);
    return std::nullopt;
}

std::optional<double> debug_typed_number(std::string_view text) {
    const auto blank = [](char c) { return c == ' '; };
    while (!text.empty() && blank(text.front()))
        text.remove_prefix(1);
    while (!text.empty() && blank(text.back()))
        text.remove_suffix(1);
    double number = 0;
    const auto read = std::from_chars(text.data(), text.data() + text.size(), number);
    const bool whole = !text.empty() && read.ec == std::errc{} && read.ptr == text.data() + text.size();
    return whole && std::isfinite(number) ? std::optional(number) : std::nullopt;
}

bool debug_press(std::string_view action, std::string_view value, DebugPanelState &state) {
    if (action == "switch")
        return turn_switch(value);
    if (action == "option")
        return turn_option(value);
    if (action == "do")
        return press_button(value, state);
    if (action != "fold")
        return false;
    if (const auto open = state.folded_open.find(value); open != state.folded_open.end())
        state.folded_open.erase(open);
    else
        state.folded_open.emplace(value);
    return true;
}

std::string_view debug_tip(std::string_view id) {
    const auto found = std::ranges::find(tips, id, &Tip::id);
    return found != tips.end() ? found->text : std::string_view();
}
} // namespace kf
