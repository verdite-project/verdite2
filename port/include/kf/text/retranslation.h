#ifndef KF_TEXT_RETRANSLATION_H
#define KF_TEXT_RETRANSLATION_H

// The Retranslation, a new English translation made from the Japanese release, by
// PerdueEgg (https://github.com/PerdueEgg/verdite2-mods).

#include <kf/text/script.h>

#include <optional>
#include <span>
#include <string_view>

namespace kf::text {
[[nodiscard]] std::span<const PictureWords> retranslated_pictures(); // by archive, then entry
[[nodiscard]] std::span<const std::u16string_view> retranslated_hud_messages(); // in the page's order
[[nodiscard]] std::span<const LabelWords> retranslated_labels();

// A menu's own label, or one drawn anywhere else: QUIT is not the same words in both.
enum class LabelPlace { window, elsewhere };
[[nodiscard]] std::optional<std::u16string_view> retranslated_label(std::u16string_view us, LabelPlace place);
} // namespace kf::text

#endif // KF_TEXT_RETRANSLATION_H
