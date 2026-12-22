#include <kf/platform/look_lead.h>

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

using namespace kf;

namespace {
std::optional<CameraPose> facing(int pitch, int yaw) {
    CameraPose out{};
    out.rotation = {static_cast<s16>(pitch), static_cast<s16>(yaw), 0, 0};
    return out;
}
} // namespace

TEST_CASE("look lead: the mouse's turn shows until the picture that has it is drawn") {
    LookLead lead;
    lead.drawn(facing(0, 100));
    CHECK(lead.pending({10, 20}).vx == 10);
    CHECK(lead.pending({10, 20}).vy == 20);
    lead.taken({10, 20}); // an update took it; its picture is to come
    CHECK(lead.pending({1, 2}).vx == 11);
    CHECK(lead.pending({1, 2}).vy == 22);
    const SVECTOR applied = lead.drawn(facing(10, 120));
    CHECK(applied.vx == 10);
    CHECK(applied.vy == 20);
    CHECK(lead.pending({1, 2}).vy == 2);
}

TEST_CASE("look lead: the view is not shown past the game's pitch limit") {
    LookLead lead;
    lead.drawn(facing(690, 0));
    CHECK(lead.pending({50, 0}).vx == 10);
    lead.taken({50, 0});
    CHECK(lead.drawn(facing(700, 0)).vx == 10);
    lead.drawn(facing(4096 - 690, 0)); // as the game keeps -690
    CHECK(lead.pending({-50, 0}).vx == -10);
}

TEST_CASE("look lead: a turn the game refused was not applied, and yaw wraps") {
    LookLead lead;
    lead.drawn(facing(0, 4090));
    lead.taken({0, 20});
    CHECK(lead.drawn(facing(0, 14)).vy == 20);
    lead.taken({0, 20});
    CHECK(lead.drawn(facing(0, 14)).vy == 0);
}

TEST_CASE("look lead: nothing before the first picture of the world") {
    LookLead lead;
    CHECK(lead.pending({5, 5}).vy == 0);
    CHECK(lead.drawn(std::nullopt).vy == 0);
}
