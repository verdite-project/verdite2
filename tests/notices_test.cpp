// The notices' times and places (port/src/interface/notices.h).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "notices.h"

#include <doctest/doctest.h>

using kf::Notices;

TEST_CASE("a notice slides in, stays and slides out") {
    Notices notices;
    CHECK(notices.empty());
    notices.add("Noclip on", 1000);
    REQUIRE(notices.at(1000).size() == 1);
    CHECK(notices.at(1000)[0].in_place == doctest::Approx(0));
    const float half_way = notices.at(1140)[0].in_place;
    CHECK(half_way > 0.5f);
    CHECK(half_way < 1.0f);
    CHECK(notices.at(1280)[0].in_place == doctest::Approx(1));
    CHECK(notices.at(5999)[0].in_place == doctest::Approx(1));
    CHECK(notices.at(6100)[0].in_place < 1.0f);
    CHECK(notices.at(6220).empty());
    CHECK(notices.empty());
}

TEST_CASE("the oldest makes room, and an empty line is no notice") {
    Notices notices;
    notices.add("", 0);
    CHECK(notices.empty());
    for (std::size_t i = 0; i <= Notices::most; ++i)
        notices.add(std::to_string(i), i);
    const auto shown = notices.at(300);
    REQUIRE(shown.size() == Notices::most);
    CHECK(shown.front().text == "1");
    CHECK(shown.back().text == std::to_string(Notices::most));
}
