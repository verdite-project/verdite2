// The first start's language question (kf/platform/language_choice.h).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <kf/platform/language_choice.h>

#include <doctest/doctest.h>

#include <deque>
#include <vector>

namespace {
using kf::TextLanguage;

const kf::ChosenLanguage quit{TextLanguage::english, "quit"};

// A player who gives these answers, then leaves whatever is asked.
struct Player {
    std::deque<TextLanguage> languages;
    std::deque<std::optional<std::string>> discs;
    std::vector<std::string> told; // with each question for the disc

    std::optional<kf::ChosenLanguage> choose() {
        return kf::choose_language({[this]() -> std::optional<TextLanguage> {
                                        if (languages.empty())
                                            return std::nullopt;
                                        const TextLanguage answer = languages.front();
                                        languages.pop_front();
                                        return answer;
                                    },
                                    [this](const std::string &problem) -> std::optional<std::string> {
                                        told.push_back(problem);
                                        if (discs.empty())
                                            return std::nullopt;
                                        const auto answer = discs.front();
                                        discs.pop_front();
                                        return answer;
                                    },
                                    [](const std::string &path) -> std::optional<std::string> {
                                        return path == "japanese.cue" ? std::nullopt : std::optional("not " + path);
                                    }});
    }
};
} // namespace

TEST_CASE("English and the Retranslation need no disc") {
    for (const TextLanguage language : {TextLanguage::english, TextLanguage::retranslation}) {
        Player player{{language}, {}, {}};
        const kf::ChosenLanguage chosen = player.choose().value_or(quit);
        CHECK(chosen.language == language);
        CHECK(chosen.japanese_disc.empty());
        CHECK(player.told.empty());
    }
}

TEST_CASE("Japanese asks for its disc until one can be used") {
    Player player{{TextLanguage::japanese}, {"us.cue", "japanese.cue"}, {}};
    const kf::ChosenLanguage chosen = player.choose().value_or(quit);
    CHECK(chosen.language == TextLanguage::japanese);
    CHECK(chosen.japanese_disc == "japanese.cue");
    CHECK(player.told == std::vector<std::string>{"", "not us.cue"});
}

TEST_CASE("Leaving the disc's question goes back to the language") {
    Player player{{TextLanguage::japanese, TextLanguage::english}, {"us.cue", std::nullopt}, {}};
    const kf::ChosenLanguage chosen = player.choose().value_or(quit);
    CHECK(chosen.language == TextLanguage::english);
    CHECK(chosen.japanese_disc.empty());
}

TEST_CASE("Quitting chooses nothing") { CHECK_FALSE(Player{}.choose()); }
