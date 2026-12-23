#ifndef KF_TEXT_RETRANSLATION_H
#define KF_TEXT_RETRANSLATION_H

// The Retranslation, a new English translation made from the Japanese release, by
// PerdueEgg (https://github.com/PerdueEgg/verdite2-mods).

#include <kf/text/hud_text.h>
#include <kf/text/script.h>

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace kf::text {
[[nodiscard]] std::span<const PictureWords> retranslated_pictures(); // by archive, then entry
[[nodiscard]] std::span<const std::u16string_view> retranslated_hud_messages(); // in the page's order
[[nodiscard]] std::span<const LabelWords> retranslated_labels();

// A menu's own label, or one drawn anywhere else: QUIT is not the same words in both.
enum class LabelPlace { window, elsewhere };
[[nodiscard]] std::optional<std::u16string_view> retranslated_label(std::u16string_view us, LabelPlace place);

// The words in use: the ones above, until a translator's workbook changes some
// (workbook.h). The setters are false for what the game does not have.
class RetranslatedText {
public:
    RetranslatedText();

    // Null for one with none.
    [[nodiscard]] const std::u16string *picture(int archive, int entry) const;
    [[nodiscard]] const std::u16string *label(std::u16string_view us, LabelPlace place) const;
    [[nodiscard]] const std::array<std::u16string, hud_message_count> &messages() const { return messages_; }

    bool set_picture(int archive, int entry, std::u16string words);
    bool set_label(std::u16string_view us, LabelPlace place, std::u16string words);
    bool set_message(std::size_t index, std::u16string words);

    [[nodiscard]] int differences_from(const RetranslatedText &other) const;

private:
    using Labels = std::map<std::u16string, std::u16string, std::less<>>; // by their US words
    std::map<std::pair<int, int>, std::u16string> pictures_;               // by archive and entry
    Labels labels_;
    Labels window_labels_; // the few that differ there
    std::array<std::u16string, hud_message_count> messages_;
};
} // namespace kf::text

#endif // KF_TEXT_RETRANSLATION_H
