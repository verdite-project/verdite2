// The interface in other languages (port/src/interface/words.h) and its table (res/words.txt).
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "settings_options.h"
#include "setup_spec.h"
#include "words.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <set>

using namespace kf;

namespace {
constexpr std::string_view small =
    "# a note\n\nOff\nDesligado\nDesactivado\n\nStep {} of {}\nEtapa {} de {}\nPaso {} de {}\n"
    "\nNot saved: {}\nNão salvo: {}\nNo guardado: {}\n\nHalf\nMeio\n";

std::string shipped_table() {
    std::ifstream file(KF_WORDS, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}

// Names, sizes and codes are the same in every language.
bool needs_no_words(const std::string &text) {
    static const std::set<std::string> same = {"Português (Brasil)", "Español (Latinoamérica)", "SSAO"};
    const auto letters = std::ranges::count_if(text, [](unsigned char c) { return std::isalpha(c) != 0; });
    return letters < 3 || same.contains(text) || text.ends_with(" fps") || text.ends_with(" (original)");
}

struct Texts {
    std::set<std::string> all;
    void add(const std::string &text) {
        for (std::size_t at = 0; at <= text.size();) { // the setup writes each paragraph by itself
            const std::size_t end = std::min(text.find("\n\n", at), text.size());
            if (const std::string part = text.substr(at, end - at); !needs_no_words(part))
                all.insert(part);
            at = end + 2;
        }
    }
    void add(const std::vector<verdite::OptionPage> &pages) {
        for (const auto &page : pages) {
            add(page.title);
            for (const auto &section : page.sections) {
                add(section.title);
                for (const auto &row : section.rows) {
                    add(row.label);
                    add(row.help);
                    for (const auto &choice : row.choices)
                        add(choice.label);
                }
            }
        }
    }
    void add(const verdite::SetupSpec &spec) {
        for (const auto &preset : spec.presets) {
            add(preset.label);
            add(preset.help);
        }
        for (const auto &tier : spec.tiers) {
            add(tier.label);
            add(tier.help);
        }
        for (const auto &page : spec.pages) {
            add(page.title);
            add(page.text);
            for (const auto &item : page.items)
                if (const auto *group = std::get_if<verdite::SetupGroup>(&item)) {
                    add(group->label);
                    add(group->help);
                    for (const auto &choice : group->choices) {
                        add(choice.label);
                        add(choice.help);
                    }
                }
        }
        add(spec.welcome.title);
        add(spec.welcome.text);
        add(spec.welcome.prompt);
        add(spec.welcome.skip_label);
    }
};
} // namespace

TEST_CASE("a text is said whole, or around what it holds") {
    const Words words(small, InterfaceLanguage::portuguese);
    CHECK(words.said("Off") == "Desligado");
    CHECK(words.said("Step 2 of 10") == "Etapa 2 de 10");
    CHECK(words.said("Not saved: disk full") == "Não salvo: disk full");
    CHECK(words.said("Not saved: Off") == "Não salvo: Desligado");
    CHECK(Words(small, InterfaceLanguage::spanish).said("Step 2 of 10") == "Paso 2 de 10");
}

TEST_CASE("a text without words is left as it is") {
    const Words words(small, InterfaceLanguage::spanish);
    CHECK_FALSE(words.said("On"));
    CHECK_FALSE(words.said("Step 2"));
    CHECK_FALSE(words.said("Step  of 3"));
    CHECK_FALSE(words.said("Half"));
    CHECK_FALSE(words.said(""));
    CHECK_FALSE(Words(small, InterfaceLanguage::english).said("Off"));
}

TEST_CASE("every row and page of the windows has its words") {
    Settings settings;
    const auto now = [&settings]() -> const Settings & { return settings; };
    Texts texts;
    texts.add(settings_option_pages({now, [](const auto &) {}, [] {}, [](verdite::StatePlace) {}, {}, {}}));
    texts.add(setup_option_pages({now, [](const auto &) {}, {}, {}, {}, {}}));
    const SetupMonitor monitor{2560, 1440, 144};
    texts.add(setup_spec(settings, SetupRun::first, monitor));
    texts.add(setup_spec(settings, SetupRun::again, std::nullopt));
    for (const char *written : {"Settings", "Setup", "Ready", "These choices will be applied:", "Set everything to",
                                "Keep as is", "Custom", "Step 1 of 6", "Update available", "Open the download page",
                                "Skip this version", "Later", "Verdite2 v0.9 is out. You have v0.8.",
                                "Area 3, upper floor", "R3 or G to close", "No gamepad is connected.",
                                "Left stick -0.50, +0.25. Right stick +0.00, +1.00."})
        texts.add(std::string(written));
    const std::string table = shipped_table();
    REQUIRE(texts.all.size() > 300);
    for (const auto language : {InterfaceLanguage::portuguese, InterfaceLanguage::spanish}) {
        const Words words(table, language);
        for (const std::string &text : texts.all) {
            CAPTURE(text);
            CHECK(words.said(text));
        }
    }
}
