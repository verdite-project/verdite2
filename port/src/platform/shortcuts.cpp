#include <kf/platform/shortcuts.h>

#include <kf/platform/host.h>
#include <kf/platform/icon_pose.h>
#include <kf/platform/menu_font.h>
#include <kf/platform/shortcut_hooks.h>
#include <kf/platform/spell_crystal.h>
#include <kf/psx/sdk.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <utility>

namespace kf {
namespace {
constexpr std::int64_t ns_per_ms = 1'000'000;
// Longer than this between two of the player's updates, a menu, a message or a scene was
// between them, and the presses belong to it.
constexpr std::int64_t update_gap_ms = 250;
constexpr int step_sound = 0x10, refusal_sound = 0x12; // the menu's cursor and cancel
constexpr int first_slot = 1, last_slot = 15;          // what a card's blocks allow
constexpr int weapon_ids = 18;

struct PosedIcon {
    double width, height;
    IconPose pose;
};

struct State {
    ShortcutOptions options;
    ShortcutKeys keys = shortcut_keys({});
    std::string card_folder;
    Loadout loadout;
    CrossLook cross;
    PressCounts presses{};
    std::optional<int> own_key; // a hotkey whose own key was pressed
    u32 gamepad_held = 0;
    bool weapon_swap_waits = false; // for a swing to end
    std::int64_t updated_ms = -update_gap_ms - 1;
    std::map<int, PosedIcon> icons; // by item
};
State state;

std::int64_t now_ms() { return static_cast<std::int64_t>(host_clock_ns()) / ns_per_ms; }
bool in_world() { return state.options.enabled && now_ms() - state.updated_ms <= update_gap_ms; }

void forget_presses() {
    state.presses = {};
    state.own_key.reset();
}

int take(ShortcutPress press) { return std::exchange(state.presses[static_cast<std::size_t>(press)], 0); }

Held held_from(KfHeld held) { return {held.spell, held.item}; }
KfHeld held_to(Held held) { return {held.spell, held.item}; }

std::array<int, spell_count> costs_of(const KfEquipped &equipped) {
    std::array<int, spell_count> costs{};
    std::ranges::copy(equipped.spell_costs, costs.begin());
    return costs;
}

void play(KfShortcutTurn &turn, int sound) {
    if (turn.sound_count < static_cast<int>(std::size(turn.sounds)))
        turn.sounds[turn.sound_count++] = sound;
}

void answer(KfShortcutTurn &turn, Card card, bool did) {
    if (did)
        state.cross.wake(now_ms());
    else
        state.cross.refuse(card, now_ms());
    play(turn, did ? step_sound : refusal_sound);
}

// A weapon sold or dropped leaves its slot; so does anything that is out as well.
void drop_lost(const KfEquipped &equipped) {
    Hand &right = state.loadout.right, &left = state.loadout.left;
    if (right.away() != nothing_held && (right.away() >= weapon_ids || equipped.item_counts[right.away()] == 0 ||
                                         right.away() == equipped.weapon))
        right.drop_away();
    if (left.away() != nothing_held && (left.away() >= KF_SPELLS || left.away() == equipped.spell))
        left.drop_away();
}

void swap_weapon(const KfEquipped &equipped, KfShortcutTurn &turn) {
    const bool waited = std::exchange(state.weapon_swap_waits, false);
    const bool pressed = take(ShortcutPress::swap_weapon) > 0;
    if (!pressed && !waited)
        return;
    const bool possible = state.loadout.right.away() != equipped.weapon;
    if (pressed)
        answer(turn, Card::weapon, possible);
    if (!possible)
        return;
    if (equipped.swinging != 0) {
        state.weapon_swap_waits = true;
        return;
    }
    if (const auto taken = state.loadout.right.swap(equipped.weapon)) {
        turn.swaps_weapon = 1;
        turn.weapon = *taken;
    }
}

void swap_spell(const KfEquipped &equipped, KfShortcutTurn &turn) {
    if (take(ShortcutPress::swap_spell) == 0)
        return;
    const auto taken = state.loadout.left.swap(equipped.spell);
    answer(turn, Card::magic, taken.has_value());
    if (taken) {
        turn.swaps_spell = 1;
        turn.spell = *taken;
    }
}

void step_hotkey(const KfEquipped &equipped, KfShortcutTurn &turn) {
    const int steps = take(ShortcutPress::next_hotkey) - take(ShortcutPress::previous_hotkey);
    if (steps != 0)
        answer(turn, Card::hotkey, state.loadout.step(steps, held_from(equipped.select)));
}

void use_hotkey(const KfEquipped &equipped, bool select_pressed, KfShortcutTurn &turn) {
    std::optional<int> used = std::exchange(state.own_key, std::nullopt);
    if (take(ShortcutPress::use_hotkey) > 0 || select_pressed)
        used = state.loadout.current;
    if (!used)
        return;
    const Held held = state.loadout.held(*used, held_from(equipped.select));
    turn.uses = 1;
    turn.held = held_to(held);
    if (held.empty())
        answer(turn, Card::hotkey, false);
    else
        state.cross.wake(now_ms());
}

// ---- the files beside a memory card save

std::string file_of(std::string_view kind, int slot) {
    return state.card_folder + std::string(kind) + "_slot" + std::to_string(slot) + ".txt";
}

std::string read_file(const std::string &path) {
    std::ifstream file(path, std::ios::binary);
    return file ? std::string(std::istreambuf_iterator<char>(file), {}) : std::string();
}

void write_file(const std::string &path, const std::string &text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file << text;
    file.close();
    if (!file)
        std::fprintf(stderr, "kf2: shortcuts: %s could not be written\n", path.c_str());
}

// ---- in a save state

std::vector<std::byte> capture() {
    const std::string text = hotkeys_text(state.loadout) + hands_text(state.loadout);
    const auto bytes = std::as_bytes(std::span(text));
    return {bytes.begin(), bytes.end()};
}

std::function<void()> read_state(std::span<const std::byte> bytes) {
    std::string text(bytes.size(), '\0');
    std::ranges::transform(bytes, text.begin(), [](std::byte byte) { return static_cast<char>(byte); });
    std::size_t hands = 0;
    for (int line = 1; line < hotkey_count; ++line) {
        hands = text.find('\n', hands);
        if (hands == std::string::npos)
            return nullptr;
        ++hands;
    }
    return [loadout = loadout_from(std::string_view(text).substr(0, hands), std::string_view(text).substr(hands))] {
        shortcuts_put(loadout);
    };
}

// ---- words in the menu's font

void write_label(std::string_view text, char *out) {
    std::size_t length = 0;
    for (const char letter : text) {
        const char capital = letter >= 'a' && letter <= 'z' ? static_cast<char>(letter - 'a' + 'A') : letter;
        if (length + 1 < KF_SHORTCUT_TEXT && kf_menu_glyph(capital) != KF_MENU_GLYPH_NONE)
            out[length++] = capital;
    }
    out[length] = '\0';
}

std::string hotkey_name(int hotkey) {
    constexpr std::size_t longest = 10;
    if (state.options.key_labels)
        for (const auto &[key, does] : state.keys)
            if (!does.press && does.hotkey == hotkey)
                return key.substr(0, longest);
    return "HOTKEY " + std::to_string(hotkey + 1);
}

IconPose pose_of(int item, std::span<const ModelPoint> points, double width, double height) {
    constexpr std::array head_weapons = {3, 4, 6}; // the morning star, the battle hammer, the crescent axe
    if (item >= weapon_ids)
        return item_pose(points, width, height);
    const bool head = std::ranges::find(head_weapons, item) != head_weapons.end();
    return weapon_pose(points, width, height, head ? NamingEnd::head : NamingEnd::guard);
}

const IconPose &posed(int item, std::span<const SVECTOR> vertices, const KfCardBox &inside) {
    const auto known = state.icons.find(item);
    if (known != state.icons.end() && known->second.width == inside.width && known->second.height == inside.height)
        return known->second.pose;
    std::vector<ModelPoint> points;
    points.reserve(vertices.size());
    for (const SVECTOR &vertex : vertices)
        points.push_back({vertex.vx, vertex.vy, vertex.vz});
    const PosedIcon icon{static_cast<double>(inside.width), static_cast<double>(inside.height),
                         pose_of(item, points, inside.width, inside.height)};
    return state.icons.insert_or_assign(item, icon).first->second.pose;
}

std::uint64_t shown_as(const KfCardContents &card, int hotkey) {
    std::uint64_t shown = card.model;
    for (const int part : {card.level, card.count + 1, hotkey})
        shown = shown << 8 | static_cast<u8>(part);
    return shown;
}

KfCardContents card_of(Held held, const KfEquipped &equipped) {
    if (const auto crystal = spell_crystal(held.spell, costs_of(equipped)))
        return {crystal->item, crystal->level, -1};
    if (held.item == nothing_held)
        return {KF_NOTHING, 0, -1};
    return {held.item, 0, equipped.item_counts[held.item]};
}
} // namespace

const StateCompanion shortcuts_in_states = {"shortcuts", capture, read_state};

void shortcuts_set_options(const ShortcutOptions &options) {
    if (options == state.options)
        return;
    state.options = options;
    state.keys = shortcut_keys(options.keys);
    state.cross.set_fades(options.fades);
}

bool shortcuts_need_both_sticks(const ShortcutOptions &options) {
    return options.enabled && options.pad != PadScheme::original;
}

void shortcuts_start(const std::string &card_folder) {
    state.card_folder = card_folder;
    if (!card_folder.empty() && !card_folder.ends_with('/') && !card_folder.ends_with('\\'))
        state.card_folder += '/';
    save_states_carry(shortcuts_in_states);
}

bool shortcuts_key_down(std::string_view key) {
    const auto bound = state.keys.find(key);
    if (bound == state.keys.end() || !in_world())
        return false;
    if (bound->second.press)
        shortcuts_press(*bound->second.press);
    else
        state.own_key = bound->second.hotkey;
    return true;
}

void shortcuts_pad_held(u32 buttons) {
    const u32 pressed = buttons & ~std::exchange(state.gamepad_held, buttons);
    if (state.options.enabled)
        count_presses(state.options.pad, pressed, state.presses);
}

CardLook shortcuts_contents_look(Card card) { return state.cross.contents(card, now_ms()); }
CardLook shortcuts_frame_look(Card card) { return state.cross.frame(card, now_ms()); }

void shortcuts_press(ShortcutPress press) { ++state.presses[static_cast<std::size_t>(press)]; }
const Loadout &shortcuts_loadout() { return state.loadout; }

void shortcuts_put(const Loadout &loadout) {
    state.loadout = loadout;
    state.weapon_swap_waits = false;
    state.cross.forget();
    forget_presses();
}
} // namespace kf

using namespace kf;

extern "C" {
int kf_hook_shortcuts_on(void) { return state.options.enabled ? 1 : 0; }

unsigned int kf_hook_shortcut_pad(unsigned int buttons) {
    return pad_in_scheme(state.options.pad, buttons, state.gamepad_held);
}

KfShortcutTurn kf_hook_shortcut_turn(const KfEquipped *equipped, int select_pressed) {
    KfShortcutTurn turn{};
    if (now_ms() - std::exchange(state.updated_ms, now_ms()) > update_gap_ms)
        forget_presses();
    drop_lost(*equipped);
    swap_weapon(*equipped, turn);
    swap_spell(*equipped, turn);
    step_hotkey(*equipped, turn);
    use_hotkey(*equipped, select_pressed != 0, turn);
    return turn;
}

void kf_hook_shortcut_title(enum KfShortcutPage page, char text[KF_SHORTCUT_TEXT]) {
    switch (page) {
    case KF_PAGE_WEAPON: write_label("RIGHT HAND", text); return;
    case KF_PAGE_SPELL: write_label("LEFT HAND", text); return;
    case KF_PAGE_HOTKEY: write_label(state.options.key_labels ? "HOTKEYS" : "SHORTCUTS", text); return;
    }
}

void kf_hook_shortcut_place_name(enum KfShortcutPage page, int place, char text[KF_SHORTCUT_TEXT]) {
    switch (page) {
    case KF_PAGE_WEAPON: write_label("WEAPON " + std::to_string(place + 1), text); return;
    case KF_PAGE_SPELL: write_label("MAGIC " + std::to_string(place + 1), text); return;
    case KF_PAGE_HOTKEY: write_label(hotkey_name(place), text); return;
    }
}

int kf_hook_shortcut_row_label(char text[KF_SHORTCUT_TEXT]) {
    if (!state.options.enabled || !state.options.key_labels)
        return 0;
    write_label("HOTKEYS", text);
    return 1;
}

KfHeld kf_hook_shortcut_place_holds(enum KfShortcutPage page, int place, const KfEquipped *equipped) {
    switch (page) {
    case KF_PAGE_WEAPON: return {KF_NOTHING, state.loadout.right.in_slot(place, equipped->weapon)};
    case KF_PAGE_SPELL: return {state.loadout.left.in_slot(place, equipped->spell), KF_NOTHING};
    case KF_PAGE_HOTKEY: break;
    }
    return held_to(state.loadout.held(place, held_from(equipped->select)));
}

int kf_hook_shortcut_assign(enum KfShortcutPage page, int place, KfHeld picked, const KfEquipped *equipped) {
    switch (page) {
    case KF_PAGE_WEAPON: return state.loadout.right.assign(place, picked.item, equipped->weapon) ? 1 : 0;
    case KF_PAGE_SPELL: return state.loadout.left.assign(place, picked.spell, equipped->spell) ? 1 : 0;
    case KF_PAGE_HOTKEY: break;
    }
    if (place > 0 && place < hotkey_count)
        state.loadout.hotkeys[static_cast<std::size_t>(place)] = held_from(picked);
    return place == 0 ? 1 : 0;
}

void kf_hook_cards(const KfEquipped *equipped, KfCardContents cards[KF_CARD_COUNT]) {
    cards[KF_CARD_MAGIC] = card_of({equipped->spell, nothing_held}, *equipped);
    cards[KF_CARD_WEAPON] = {equipped->weapon, 0, -1};
    cards[KF_CARD_HOTKEY] = card_of(state.loadout.held(state.loadout.current, held_from(equipped->select)), *equipped);
    for (int card = 0; card < KF_CARD_COUNT; ++card)
        state.cross.shows(static_cast<Card>(card), shown_as(cards[card], card == KF_CARD_HOTKEY ? state.loadout.current : 0),
                          now_ms());
}

void kf_hook_cards_drawn(void) { state.cross.drawn(now_ms()); }

int kf_hook_card_grows(enum KfCard card) { return shortcuts_frame_look(static_cast<Card>(card)).grow; }

void kf_hook_card_pose(int item, const void *svectors, int count, const KfCardBox *inside, KfIconPose *out) {
    constexpr TurnMatrix preview_light = {0x800, 0x800, -0x800, 0, 0, -0x800, 0x1000, 0, -0x800};
    constexpr double most = 32767;
    const IconPose &pose = posed(item, {static_cast<const SVECTOR *>(svectors), static_cast<std::size_t>(count)}, *inside);
    const TurnMatrix light = product(preview_light, pose.turn);
    for (std::size_t i = 0; i < pose.turn.size(); ++i) {
        out->draw[i / 3][i % 3] = static_cast<short>(std::lround(std::clamp(pose.turn[i] * pose.scale, -most, most)));
        out->light[i / 3][i % 3] = static_cast<short>(std::clamp(light[i], -32768, 32767));
    }
    out->x = static_cast<int>(std::lround(inside->x + inside->width / 2.0 + pose.at_x - pose.focus_x * pose.scale));
    out->y = static_cast<int>(std::lround(inside->y + inside->height / 2.0 + pose.at_y - pose.focus_y * pose.scale));
}

void kf_hook_player_reset(void) { shortcuts_put({}); }

void kf_hook_card_read(int slot) {
    if (slot >= first_slot && slot <= last_slot)
        shortcuts_put(loadout_from(read_file(file_of("shortcuts", slot)), read_file(file_of("hands", slot))));
}

// Kept while on, or while there is anything to lose, so turning it off loses nothing and a
// player who never used it gets no files.
void kf_hook_card_written(int slot) {
    if (slot < first_slot || slot > last_slot || !(state.options.enabled || state.loadout.worth_keeping()))
        return;
    write_file(file_of("shortcuts", slot), hotkeys_text(state.loadout));
    write_file(file_of("hands", slot), hands_text(state.loadout));
}
}
