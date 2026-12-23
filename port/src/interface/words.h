#ifndef KF_INTERFACE_WORDS_H
#define KF_INTERFACE_WORDS_H

// The interface's texts in the player's language, looked up by their English.
// The windows write English; the shell has every text said through here.

#include <kf/platform/interface_options.h>

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kf {
class Words {
public:
    // The table is res/words.txt, whose head says how it is written.
    Words(std::string_view table, InterfaceLanguage language);
    // Nothing for a text the table does not have, and for every text in English.
    std::optional<std::string> said(std::string_view english) const;

private:
    // A text around what stands at its {} marks: one part more than marks.
    struct Pattern {
        std::vector<std::string> english, said;
    };
    std::optional<std::string> filled(const Pattern &pattern, std::string_view english) const;

    std::map<std::string, std::string, std::less<>> whole_;
    std::vector<Pattern> patterns_;
};
} // namespace kf

#endif // KF_INTERFACE_WORDS_H
