#include "japanese_layer.h"

#include <kf/text/japanese_disc.h>
#include <kf/text/menu_text.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <system_error>

namespace kf {
namespace {
std::optional<JapaneseGame> game; // set once, before the game starts

bool is_disc_file(const std::filesystem::path &path) {
    constexpr std::array<const char *, 4> extensions = {".cue", ".CUE", ".chd", ".CHD"};
    return std::ranges::find(extensions, path.extension()) != extensions.end();
}

std::vector<std::filesystem::path> discs_in(const std::filesystem::path &folder) {
    std::vector<std::filesystem::path> discs;
    std::error_code problem; // a folder that is not there has none
    for (std::filesystem::directory_iterator at(folder, problem), end; !problem && at != end; at.increment(problem))
        if (is_disc_file(at->path()))
            discs.push_back(at->path());
    std::ranges::sort(discs);
    return discs;
}

bool is_japanese(const DiscImage &disc) {
    return disc.volume_id() == "SLPS-00069" || disc.volume_id() == "SLPS-91003";
}

std::optional<DiscImage> open_japanese(const std::filesystem::path &path) {
    auto opened = DiscImage::open(path);
    if (const auto *problem = std::get_if<std::string>(&opened)) {
        std::fprintf(stderr, "kf2: japanese: %s\n", problem->c_str());
        return std::nullopt;
    }
    auto disc = std::get<DiscImage>(std::move(opened));
    if (!is_japanese(disc))
        return std::nullopt;
    return disc;
}

JapaneseGame read_game(const DiscImage &us, const DiscImage &japanese) {
    JapaneseGame read;
    auto script = text::JapaneseScript::read(us.read_file("GAME.EXE"), japanese.read_file("GAME.EXE"));
    if (const auto *problem = std::get_if<std::string>(&script))
        std::fprintf(stderr, "kf2: japanese: the menus stay English: %s\n", problem->c_str());
    else
        read.script = std::get<text::JapaneseScript>(std::move(script));
    const std::vector<u8> pages = text::archive_entry(japanese.read_file("CD/COM/FDAT.T"), text::shared_pages_entry);
    read.font_page = text::video_block(pages, text::menu_page_x, text::menu_page_y);
    read.opening_songs = japanese.read_file("OP/OP.D");
    read.ending_song = japanese.read_file("OP/ED.D");
    return read;
}

void report(const DiscImage &japanese, const text::JapaneseLayer &layer, const text::JapaneseScript *script) {
    std::printf("kf2: japanese: %s: %zu sectors and %zu movies from it, %zu menu labels\n",
                japanese.volume_id().c_str(), layer.layer.sectors.size(), layer.layer.ranges.size(),
                script ? script->label_count() : 0);
    for (const std::string &file : layer.left_out)
        std::fprintf(stderr, "kf2: japanese: %s stays the US one: the Japanese one does not match\n", file.c_str());
    if (script)
        for (const std::string &label : script->left_out())
            std::fprintf(stderr, "kf2: japanese: no Japanese for %s\n", label.c_str());
}
} // namespace

std::optional<DiscImage> find_japanese_disc(const std::filesystem::path &us_disc,
                                            const std::filesystem::path &chosen) {
    if (!chosen.empty())
        if (auto disc = open_japanese(chosen))
            return disc;
    const std::filesystem::path folder = us_disc.parent_path();
    for (const std::filesystem::path &place : {folder, folder / "Japanese discs", folder / "japanese"})
        for (const std::filesystem::path &path : discs_in(place.empty() ? "." : place))
            if (path != us_disc)
                if (auto disc = open_japanese(path))
                    return disc;
    return std::nullopt;
}

std::optional<std::string> japanese_disc_problem(const std::filesystem::path &path) {
    const auto opened = DiscImage::open(path);
    if (const auto *problem = std::get_if<std::string>(&opened))
        return *problem;
    if (!is_japanese(std::get<DiscImage>(opened)))
        return "This is not the Japanese King's Field II (SLPS-00069 or SLPS-91003).";
    return std::nullopt;
}

void japanese_start(const std::filesystem::path &us_disc, const std::filesystem::path &chosen) {
    const DiscImage *us = psx::disc_in_drive();
    if (!us || !us->volume_id().starts_with("SLUS-00158"))
        return;
    auto japanese = find_japanese_disc(us_disc, chosen);
    if (!japanese) {
        std::fprintf(stderr, "kf2: japanese: no Japanese King's Field II (SLPS-00069 or SLPS-91003) beside %s or "
                             "in its \"japanese\" folder; the game is in English\n",
                     us_disc.string().c_str());
        return;
    }
    game = read_game(*us, *japanese);
    text::JapaneseLayer built = text::japanese_layer(*us, *japanese);
    report(*japanese, built, game->script ? &*game->script : nullptr);
    built.layer.source = std::move(japanese);
    psx::disc_lay_over(std::move(built.layer));
}

const JapaneseGame *japanese_game() { return game ? &*game : nullptr; }
} // namespace kf
