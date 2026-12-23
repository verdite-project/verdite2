// The flash recorder's writer (port/src/platform/picture_writer.h), into a folder of its own.
#include "picture_writer.h"

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <SDL3/SDL_surface.h>

#include <chrono>
#include <fstream>
#include <iterator>
#include <random>

using namespace kf;
namespace fs = std::filesystem;

namespace {
struct TestFolder {
    fs::path path = fs::temp_directory_path() / ("picture_writer_" + std::to_string(std::random_device{}()));
    TestFolder() { fs::create_directories(path); }
    ~TestFolder() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    TestFolder(const TestFolder &) = delete;
    TestFolder &operator=(const TestFolder &) = delete;
};

Image picture_of(u8 red) { return {2, 1, {red, 20, 30, 0, red, 40, 50, 0}}; }

PictureWriter::Result wait_for(const PictureWriter &writer) {
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < until) {
        if (const auto result = writer.result())
            return *result;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return {0, "timed out"};
}
} // namespace

TEST_CASE("pictures come back as they were, opaque, and the notes after them") {
    const TestFolder folder;
    PictureWriter writer(folder.path);
    writer.add("0000.png", picture_of(10));
    writer.add("0001.png", picture_of(200));
    CHECK_FALSE(writer.result());
    writer.finish("notes\n");
    const auto result = wait_for(writer);
    CHECK(result.problem.empty());
    CHECK(result.pictures == 2);
    SDL_Surface *read = SDL_LoadPNG((folder.path / "0001.png").string().c_str());
    REQUIRE(read);
    Uint8 r = 0, g = 0, b = 0, a = 0;
    CHECK(SDL_ReadSurfacePixel(read, 1, 0, &r, &g, &b, &a));
    SDL_DestroySurface(read);
    CHECK(r == 200);
    CHECK(g == 40);
    CHECK(b == 50);
    CHECK(a == 255);
    std::ifstream notes(folder.path / "pictures.txt");
    CHECK(std::string(std::istreambuf_iterator<char>(notes), {}) == "notes\n");
}

TEST_CASE("the first problem is told, and nothing is written after it") {
    const TestFolder folder;
    PictureWriter writer(folder.path);
    writer.add("no-such-folder/0000.png", picture_of(1));
    writer.add("0001.png", picture_of(2));
    writer.finish("notes\n");
    const auto result = wait_for(writer);
    CHECK_FALSE(result.problem.empty());
    CHECK(result.pictures == 0);
    CHECK_FALSE(fs::exists(folder.path / "0001.png"));
}

TEST_CASE("let go early, it still writes what it was given") {
    const TestFolder folder;
    { PictureWriter(folder.path).add("0000.png", picture_of(3)); }
    CHECK(fs::exists(folder.path / "0000.png"));
}
