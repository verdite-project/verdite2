#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "effect_glow.h"
#include "effect_lights.h"

#include <doctest/doctest.h>

#include <vector>

using namespace kf;
using namespace kf::psx;

namespace {
constexpr double step = 1.0 / 15;
constexpr Glow blue = {{0.2f, 0.4f, 1.0f}, 0.8f}, orange = {{1.0f, 0.6f, 0.1f}, 0.8f};

// Video memory with a direct-colour page at 0, 0, all of one colour.
std::vector<u16> page_of(u16 color) { return std::vector<u16>(std::size_t{1024} * 512, color); }
GlowFace square(BlendMode blend) { return {{0, 0, 0, 0, TextureFormat::Direct16}, blend, {0, 0}, {15, 15}}; }
float brightest(const PointLight &light) { return std::max({light.color[0], light.color[1], light.color[2]}); }
} // namespace

TEST_CASE("a model glows when most of it is added to the picture, in its texels' colour") {
    const std::vector<u16> words = page_of(31 | 15 << 5); // red and half as much green
    const std::vector<GlowFace> added = {square(BlendMode::add)};
    const Glow glow = glow_of(added, words).value_or(Glow{});
    CHECK(glow.color[0] == 1);
    CHECK(glow.color[1] == doctest::Approx(0.5).epsilon(0.05));
    CHECK(glow.color[2] == 0);
    CHECK(glow.brightness == doctest::Approx(1));

    CHECK(glow_of(std::vector{square(BlendMode::add_quarter)}, words));
    CHECK_FALSE(glow_of(std::vector{square(BlendMode::opaque)}, words));
    CHECK_FALSE(glow_of(std::vector{square(BlendMode::average)}, words));
    CHECK_FALSE(glow_of(std::vector{square(BlendMode::subtract)}, words));
    CHECK_FALSE(glow_of(std::vector{square(BlendMode::add), square(BlendMode::opaque), square(BlendMode::opaque)}, words));
}

TEST_CASE("a model too dark, or with nothing in it, gives off no light") {
    const std::vector<GlowFace> added = {square(BlendMode::add)};
    CHECK_FALSE(glow_of(added, page_of(4 | 4 << 5)));
    CHECK_FALSE(glow_of(added, page_of(0)));
    CHECK_FALSE(glow_of(added, {}));
    CHECK_FALSE(glow_of({}, page_of(31)));
}

TEST_CASE("a bolt and its trail are one light at their middle, another colour's its own") {
    EffectLights lights;
    lights.seen(blue, {0, 0, 0});
    lights.seen(blue, {1000, 0, 0});
    lights.seen(orange, {0, 0, 0});
    const std::vector<PointLight> shown = lights.finish(step);
    REQUIRE(shown.size() == 2);
    CHECK(shown[0].place == std::array<float, 3>{500, 0, 0});
    CHECK(shown[0].back == std::array<float, 3>{0, 0, 0});
    CHECK(brightest(shown[0]) > 1.5f * 1.1f * 0.79f);
    CHECK(brightest(shown[0]) <= 1.5f * 1.1f);
}

TEST_CASE("a light moves with its effect and knows where it was") {
    EffectLights lights;
    lights.seen(blue, {0, 0, 0});
    const std::vector<PointLight> first = lights.finish(step);
    lights.seen(blue, {0, 0, 3000});
    const std::vector<PointLight> next = lights.finish(step);
    REQUIRE(next.size() == 1);
    CHECK(next[0].place[2] == 3000);
    CHECK(next[0].back[2] == -3000);
    CHECK(next[0].color_before == first[0].color);
}

TEST_CASE("a light goes out over a third of a second where its effect was last seen") {
    EffectLights lights;
    lights.seen(blue, {0, 0, 700});
    float before = brightest(lights.finish(step)[0]);
    int updates = 0;
    for (std::vector<PointLight> shown = lights.finish(step); !shown.empty(); shown = lights.finish(step)) {
        REQUIRE(shown.size() == 1);
        CHECK(shown[0].place[2] == 700);
        CHECK(brightest(shown[0]) < before);
        before = brightest(shown[0]);
        REQUIRE(++updates < 20);
    }
    CHECK(before == 0); // the last update blends to nothing
    CHECK(updates == 6);
}

TEST_CASE("an effect that comes back is lit once, and at full strength") {
    EffectLights lights;
    lights.seen(blue, {0, 0, 0});
    CHECK(lights.finish(step).size() == 1);
    for (int i = 0; i < 3; ++i)
        CHECK(lights.finish(step).size() == 1);
    lights.seen(blue, {100, 0, 0});
    const std::vector<PointLight> shown = lights.finish(step);
    REQUIRE(shown.size() == 1);
    CHECK(brightest(shown[0]) > 1.5f * 0.79f);
}

TEST_CASE("a spell that scatters is at most six lights, and forgetting leaves none") {
    EffectLights lights;
    for (int i = 0; i < 21; ++i)
        lights.seen(blue, {static_cast<float>(i) * 5000, 0, 0});
    CHECK(lights.finish(step).size() == most_point_lights);
    lights.forget();
    CHECK(lights.finish(step).empty());
}
