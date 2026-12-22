// Shortcuts' own logic: what the hands and hotkeys hold, the pad's schemes, the keys, the
// cards' looks, the spells' crystals, the icons' poses and how a card crops a face.
#include <kf/platform/cross_look.h>
#include <kf/platform/icon_pose.h>
#include <kf/platform/loadout.h>
#include <kf/platform/pad_layout.h>
#include <kf/platform/shortcut_keys.h>
#include <kf/platform/spell_crystal.h>
#include "card_packets.h"

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace kf;

namespace {
constexpr u32 l1 = 0x4, r1 = 0x8, l2 = 0x1, r2 = 0x2, triangle = 0x10, cross_button = 0x40, square = 0x80;
constexpr u32 up = 0x1000, right = 0x2000, down = 0x4000;

int times(const PressCounts &counts, ShortcutPress press) { return counts[static_cast<std::size_t>(press)]; }
} // namespace

TEST_CASE("a hand swaps what is out for what is away, an empty slot too") {
    Hand hand(0, 5);
    CHECK(hand.swap(2) == 5);
    CHECK(hand.out() == 1);
    CHECK(hand.away() == 2);
    CHECK(hand.in_slot(1, 5) == 5);
    CHECK(hand.in_slot(0, 5) == 2);
    CHECK(Hand().swap(3) == nothing_held);
    CHECK_FALSE(Hand().swap(nothing_held).has_value());
}

TEST_CASE("a pick for the slot that is out is the game's to equip") {
    Hand hand(0, 5);
    CHECK(hand.assign(0, 7, 2));
    CHECK(hand.away() == 5);
    CHECK(hand.assign(0, 5, 2)); // the one away: they trade places
    CHECK(hand.away() == 2);
}

TEST_CASE("a pick for the other slot is kept, or moves what is out there") {
    Hand hand(0, 5);
    CHECK_FALSE(hand.assign(1, 7, 2));
    CHECK(hand == Hand(0, 7));
    CHECK_FALSE(hand.assign(1, 2, 2));
    CHECK(hand == Hand(1, 7));
    CHECK_FALSE(hand.assign(0, nothing_held, 2));
    CHECK(hand == Hand(1, nothing_held));
}

TEST_CASE("the current hotkey steps along those that hold something") {
    Loadout loadout;
    const Held select{nothing_held, 40};
    CHECK_FALSE(loadout.step(1, select));
    loadout.hotkeys[2] = {3, nothing_held};
    CHECK(loadout.step(1, select));
    CHECK(loadout.current == 2);
    CHECK(loadout.step(1, select));
    CHECK(loadout.current == 0);
    CHECK(loadout.step(-1, select));
    CHECK(loadout.current == 2);
    CHECK_FALSE(loadout.step(1, {})); // the game's own is empty
    CHECK_FALSE(loadout.step(2, select)); // there and back
}

TEST_CASE("the files read back, and a damaged one leaves its part empty") {
    Loadout loadout;
    loadout.right = Hand(1, 6);
    loadout.left = Hand(0, 4);
    loadout.hotkeys[1] = {nothing_held, 71};
    loadout.hotkeys[4] = {19, nothing_held};
    loadout.current = 4;
    CHECK(hotkeys_text(loadout) == "-1,71\n-1,-1\n-1,-1\n19,-1\n");
    CHECK(hands_text(loadout) == "1,6,0,4,4\n");
    CHECK(loadout_from(hotkeys_text(loadout), hands_text(loadout)) == loadout);
    CHECK(loadout_from("", "") == Loadout{});
    CHECK_FALSE(Loadout{}.worth_keeping());

    const Loadout read = loadout_from("x,3\r\n20,120\r\n5,9\r\n-1,8", "1,2,3");
    CHECK(read.hotkeys[1].empty());
    CHECK(read.hotkeys[2].empty()); // past the last spell and the last item
    CHECK(read.hotkeys[3] == Held{5, nothing_held});
    CHECK(read.hotkeys[4] == Held{nothing_held, 8});
    CHECK(read.right == Hand());
    CHECK(loadout_from("", "0,500,0,-7,99").current == 0);
    CHECK(loadout_from("", "99999999999999,1,1,1,1") == Loadout{});
}

TEST_CASE("the pad's schemes take the D-pad, and the modern ones the shoulders") {
    CHECK(pad_in_scheme(PadScheme::original, up | square | r1, up | square | r1) == (square | r1));
    CHECK(pad_in_scheme(PadScheme::original, up, 0) == up); // a key, or a stick that stands for it
    CHECK(pad_in_scheme(PadScheme::modern, r1 | l1 | square | r2, r1 | l1 | square | r2) == (square | triangle));
    CHECK(pad_in_scheme(PadScheme::modern, square, 0) == square); // the keyboard still attacks
    CHECK(pad_in_scheme(PadScheme::modern_triggers, r2 | l2 | r1 | triangle, r2 | l2 | r1 | triangle) ==
          (square | triangle | cross_button));
    CHECK(pad_in_scheme(PadScheme::modern_triggers, triangle, triangle) == 0);

    PressCounts counts{};
    count_presses(PadScheme::original, right | down | square, counts);
    CHECK(times(counts, ShortcutPress::swap_weapon) == 1);
    CHECK(times(counts, ShortcutPress::next_hotkey) == 1);
    CHECK(times(counts, ShortcutPress::use_hotkey) == 0);
    count_presses(PadScheme::modern, square, counts);
    count_presses(PadScheme::modern_triggers, l1, counts);
    CHECK(times(counts, ShortcutPress::use_hotkey) == 2);
}

TEST_CASE("a key the player chose is not also a default") {
    CHECK(shortcut_keys({}).at("R") == ShortcutKey{ShortcutPress::swap_weapon});
    const ShortcutKeys keys = shortcut_keys({{"hotkey2", {"R", "F"}}, {"next", {}}});
    CHECK(keys.at("R") == ShortcutKey{std::nullopt, 1});
    CHECK(keys.at("1") == ShortcutKey{ShortcutPress::swap_weapon});
    CHECK_FALSE(keys.contains("3"));
    CHECK(shortcut_key_named("hotkey5"));
    CHECK_FALSE(shortcut_key_named("hotkey6"));
}

TEST_CASE("the cards fade when idle and come back at a press") {
    CrossLook look;
    look.wake(0);
    CHECK(look.contents(Card::magic, 4000).opacity == 1);
    CHECK(look.contents(Card::magic, 4400).opacity == doctest::Approx(0.625));
    CHECK(look.contents(Card::magic, 9000).opacity == doctest::Approx(0.25));
    look.wake(9000);
    CHECK(look.contents(Card::magic, 9001).opacity == 1);
    look.set_fades(false);
    CHECK(look.contents(Card::magic, 90000).opacity == 1);
}

TEST_CASE("the cards come back solid after the HUD was away") {
    CrossLook look;
    look.drawn(100);
    look.drawn(900);
    CHECK(look.contents(Card::weapon, 6000).opacity < 1);
    look.drawn(6000);
    CHECK(look.contents(Card::weapon, 6000).opacity == 1);
}

TEST_CASE("a change pulses its card, a refusal flashes its frame") {
    CrossLook look;
    look.shows(Card::weapon, 1, 1000);
    CHECK(look.frame(Card::weapon, 1000) == CardLook{}); // the first sight is no change
    look.shows(Card::weapon, 2, 1000);
    CHECK(look.frame(Card::weapon, 1000).grow == 1);
    CHECK(look.contents(Card::weapon, 1000).brightness == doctest::Approx(1.5));
    CHECK(look.contents(Card::magic, 1000).brightness == 1);
    CHECK(look.frame(Card::weapon, 1150) == CardLook{});
    look.forget();
    look.shows(Card::weapon, 3, 2000);
    CHECK(look.frame(Card::weapon, 2000) == CardLook{});

    look.refuse(Card::hotkey, 3000);
    CHECK(look.frame(Card::hotkey, 3000).red == 1);
    CHECK(look.contents(Card::hotkey, 3000).red == 0);
    CHECK(look.frame(Card::hotkey, 3250).red == 0);
}

TEST_CASE("a spell is its element's crystal, and its rank by cost") {
    std::array<int, spell_count> costs{};
    costs[4] = 3;   // WIND CUTTER
    costs[17] = 5;  // MISSILE SHIELD
    costs[19] = 5;  // BREATH
    const auto crystal_of = [&](u8 spell) { return spell_crystal(spell, costs).value_or(SpellCrystal{}); };
    CHECK(crystal_of(4).item == 93);
    CHECK(crystal_of(4).level == 1);
    CHECK(crystal_of(17).level == 2);
    CHECK(crystal_of(19).level == 3); // as dear: by its place
    CHECK_FALSE(spell_crystal(nothing_held, costs).has_value());
}

namespace {
struct Spot {
    double x, y;
};
Spot placed(const IconPose &pose, const ModelPoint &point) {
    const auto row = [&](std::size_t at) {
        return (pose.turn[at] * point.x + pose.turn[at + 1] * point.y + pose.turn[at + 2] * point.z) / 4096.0;
    };
    return {(row(0) - pose.focus_x) * pose.scale + pose.at_x, (row(3) - pose.focus_y) * pose.scale + pose.at_y};
}
} // namespace

TEST_CASE("a blade runs off the top right of its card, its pommel bottom left") {
    // Diagonal in its own plane, as the dagger's model is: pommel, a guard a quarter in, point.
    const std::vector<ModelPoint> blade = {{-300, -200, 0}, {-110, -160, 8}, {-190, -40, 8}, {-150, -100, -8}, {300, 200, 0}};
    const IconPose pose = weapon_pose(blade, 24, 36, NamingEnd::guard);
    const Spot pommel = placed(pose, blade[0]), point = placed(pose, blade[4]);
    CHECK(pommel.x < 0);
    CHECK(pommel.y > 0);
    CHECK(point.x > 12);
    CHECK(point.y < -18);
    CHECK(std::atan2(pommel.y - point.y, point.x - pommel.x) == doctest::Approx(std::atan2(36.0, 24.0)).epsilon(0.05));
    const IconPose mace = weapon_pose(blade, 24, 36, NamingEnd::head);
    CHECK(placed(mace, blade[0]).x > 0);
    CHECK(placed(mace, blade[4]).y > 18);
}

TEST_CASE("an item is drawn larger than fits, in the middle") {
    const std::vector<ModelPoint> box = {{-100, -100, -10}, {100, -100, -10}, {-100, 100, 10}, {100, 100, 10}};
    const IconPose pose = item_pose(box, 24, 36);
    double left = 0, most = 0;
    for (const ModelPoint &corner : box) {
        left = std::min(left, placed(pose, corner).x);
        most = std::max(most, placed(pose, corner).x);
    }
    CHECK(most - left == doctest::Approx(24 * 1.3).epsilon(0.02));
    CHECK(most == doctest::Approx(-left).epsilon(0.02));
}

namespace {
DrawFace square_face() {
    DrawFace face{};
    face.shape = FaceShape::Quad;
    for (std::size_t i = 0; i < 4; ++i) {
        Vertex &corner = face.vertices[i];
        corner.x = (i & 1) != 0 ? 10.0f : 0.0f;
        corner.y = (i & 2) != 0 ? 10.0f : 0.0f;
        corner.u = corner.x / 10;
        corner.r = corner.g = corner.b = 1;
    }
    return face;
}
float area(const std::vector<DrawFace> &faces) {
    float sum = 0;
    for (const DrawFace &face : faces) {
        const auto &[a, b, c, unused] = face.vertices;
        sum += std::abs((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y)) / 2;
    }
    return sum;
}
} // namespace

TEST_CASE("a card crops a face to its inside, and what the corners hold with it") {
    using namespace kf::psx;
    const auto parts = cropped(square_face(), {2, 3, 7, 20});
    CHECK(area(parts) == doctest::Approx(5 * 7));
    for (const DrawFace &part : parts)
        for (const Vertex &corner : std::span(part.vertices).first(3)) {
            CHECK(corner.x >= doctest::Approx(2));
            CHECK(corner.x <= doctest::Approx(7));
            CHECK(corner.y >= doctest::Approx(3));
            CHECK(corner.u == doctest::Approx(corner.x / 10));
        }
    CHECK(area(cropped(square_face(), {-5, -5, 50, 50})) == doctest::Approx(100));
    CHECK(cropped(square_face(), {20, 20, 30, 30}).empty());
}

TEST_CASE("a faded card keeps what the game lays over by half half as strong") {
    using namespace kf::psx;
    DrawFace face = square_face();
    CHECK(with_look(face, {}).keep == 255);
    CHECK(with_look(face, {.opacity = 0.5f}).keep == 128);
    face.material.blend = BlendMode::average;
    CHECK(with_look(face, {}).keep == 255); // drawn as the game drew it
    CHECK(with_look(face, {.opacity = 0.5f}).keep == 64);
    const DrawFace flashed = with_look(face, {.red = 1});
    CHECK(flashed.vertices[0].r == doctest::Approx(1.8));
    CHECK(flashed.vertices[0].g == doctest::Approx(0.5));
}

TEST_CASE("a packet is a card's while its memory is") {
    using namespace kf::psx;
    const std::array<int, 4> buffer{};
    CardPackets cards;
    cards.mark({&buffer[1], &buffer[3], {}, std::nullopt});
    CHECK(cards.of(&buffer[0]) == nullptr);
    CHECK(cards.of(&buffer[1]) != nullptr);
    CHECK(cards.of(&buffer[3]) == nullptr);
    cards.forget();
    CHECK(cards.of(&buffer[1]) == nullptr);
}
