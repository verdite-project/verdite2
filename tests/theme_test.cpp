// Unit tests for the interface's colours (port/src/interface/theme.h).
#include "theme.h"

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <array>

using namespace kf;

namespace {
constexpr std::array backgrounds = {InterfaceBackground::navy, InterfaceBackground::dark, InterfaceBackground::black,
                                    InterfaceBackground::gray, InterfaceBackground::light};
constexpr std::array accents = {InterfaceAccent::gold,    InterfaceAccent::blue,    InterfaceAccent::purple,
                                InterfaceAccent::crimson, InterfaceAccent::emerald, InterfaceAccent::amber,
                                InterfaceAccent::teal,    InterfaceAccent::slate};
} // namespace

TEST_CASE("the port's own theme changes nothing") {
    constexpr std::string_view sheet = "a { color: #e8cc8a; decorator: vertical-gradient(#10121ef4 #07080ef7); }";
    CHECK(themed_sheet(sheet, {}) == sheet);
}

TEST_CASE("text is readable in every theme") {
    for (const InterfaceBackground background : backgrounds)
        for (const InterfaceAccent accent : accents) {
            const Theme theme{accent, background};
            const u32 window = themed_colour(0x10121E, theme);
            for (const u32 text : {0xE8CC8Au, 0xE6E0CCu, 0xF4EEDCu, 0x8F8B9Cu, 0xC8AE74u}) {
                CAPTURE(static_cast<int>(background));
                CAPTURE(static_cast<int>(accent));
                CAPTURE(text);
                CHECK(colour_contrast(themed_colour(text, theme), window) >= 4.5);
            }
        }
}

TEST_CASE("an accent leaves the background, a background the accent's hue") {
    const Theme teal{InterfaceAccent::teal, InterfaceBackground::navy};
    CHECK(themed_colour(0x10121E, teal) == 0x10121E);
    CHECK(themed_colour(0xE6E0CC, teal) == 0xE6E0CC);
    CHECK(themed_colour(0xE8CC8A, teal) == 0x14A3AD);
    const Theme on_black{InterfaceAccent::gold, InterfaceBackground::black};
    CHECK(themed_colour(0x10121E, on_black) == 0x000000);
    CHECK(themed_colour(0xE8CC8A, on_black) == 0xE8CC8A);
}

TEST_CASE("a sheet keeps its alphas, other colours, ids and a cut-short end") {
    const Theme theme{InterfaceAccent::teal, InterfaceBackground::black};
    CHECK(themed_sheet("#e8cc8a2c #000000d4 #d27a5a #hint { } #abc", theme) ==
          "#14a3ad2c #000000d4 #d27a5a #hint { } #abc");
    CHECK(themed_sheet("#", theme) == "#");
    CHECK(themed_sheet("##e8cc8a#e8cc8", theme) == "##14a3ad#e8cc8");
    CHECK(themed_sheet("", theme).empty());
}

TEST_CASE("contrast") {
    CHECK(colour_contrast(0x000000, 0xFFFFFF) == doctest::Approx(21));
    CHECK(colour_contrast(0x808080, 0x808080) == doctest::Approx(1));
}
