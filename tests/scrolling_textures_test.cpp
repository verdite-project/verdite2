#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "scrolling_textures.h"

#include <doctest/doctest.h>

using namespace kf;
using namespace kf::psx;

TEST_CASE("scrolling: a face finds its texture by where it reads its page") {
    ScrollingTextures textures;
    textures.moved({656, 64, 16, 64}, 2);
    const TextureSource page = {640, 0, 0, 480, TextureFormat::Indexed4};
    const ScrollingTexture found = textures.at(page, 80, 100).value_or(ScrollingTexture{});
    CHECK(found.x == 64);
    CHECK(found.y == 64);
    CHECK(found.width == 64);
    CHECK(found.height == 64);
    CHECK(found.rows_moved == 2);
    CHECK_FALSE(textures.at(page, 63, 100));  // beside it
    CHECK_FALSE(textures.at(page, 80, 128));  // below it
    CHECK_FALSE(textures.at({704, 0, 0, 480, TextureFormat::Indexed4}, 80, 100)); // another page
    // A word is two texels of 8 bits: the same place is elsewhere in the page.
    CHECK(textures.at({640, 0, 0, 480, TextureFormat::Indexed8}, 40, 100));
    textures.picture_done(); // it stands until it is moved again
    CHECK(textures.at(page, 80, 100).value_or(found).rows_moved == 0);
}

TEST_CASE("scrolling: a texture that did not move, or by all of its rows, is not one") {
    ScrollingTextures textures;
    textures.moved({640, 0, 16, 64}, 0);
    textures.moved({640, 0, 16, 64}, 64);
    textures.moved({640, 0, 0, 64}, 1);
    CHECK_FALSE(textures.at({640, 0, 0, 480, TextureFormat::Indexed4}, 1, 1));
}
