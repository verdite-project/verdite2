#ifndef KF_TEXT_JAPANESE_SCRIPT_H
#define KF_TEXT_JAPANESE_SCRIPT_H

// The menus' words in Japanese and where they go, read from the two GAME.EXE
// files. Only addresses and counts are in this program; every word and place is
// the player's own discs'.
//
// The US and Japanese programs have the same menu routines in the same order, so
// a label of one has its counterpart in the other. Here a label is known by
// what the US program draws: its cells, and for one built in code its place too.

#include <kf/platform/types.h>

#include <array>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <variant>
#include <vector>

namespace kf::text {
// Codes of the Japanese label font (japanese_font.h).
using JapaneseCodes = std::vector<u16>;

// A US label's cells, without the end mark.
using LabelCells = std::vector<u8>;
struct PlacedLabel {
    int x = 0, y = 0;
    LabelCells cells;
    auto operator<=>(const PlacedLabel &) const = default;
};
struct JapaneseLine {
    std::optional<int> x, y; // the US label's own where empty
    JapaneseCodes codes;
};
struct PanelBox {
    int x = 0, y = 0, width = 0, height = 0;
};

class JapaneseScript {
public:
    // From both programs' files, or why they cannot be used.
    [[nodiscard]] static std::variant<JapaneseScript, std::string> read(std::vector<u8> us_program,
                                                                        std::vector<u8> japanese_program);
    // The lines drawn for a US label; null when it has no Japanese. A memory
    // card message has all of its lines at its first US label and none at the rest.
    [[nodiscard]] const std::vector<JapaneseLine> *lines(const PlacedLabel &label) const;
    // The box round a memory card message, by its first US label.
    [[nodiscard]] std::optional<PanelBox> message_box(const PlacedLabel &first) const;

    [[nodiscard]] const std::vector<std::string> &left_out() const { return left_out_; } // for the log
    [[nodiscard]] std::size_t label_count() const { return placed_.size() + words_.size(); }

private:
    friend class JapaneseScriptReader;
    std::map<PlacedLabel, std::vector<JapaneseLine>> placed_;
    std::map<LabelCells, std::vector<JapaneseLine>> words_;
    std::map<PlacedLabel, PanelBox> message_boxes_;
    std::vector<std::string> left_out_;
};
} // namespace kf::text

#endif // KF_TEXT_JAPANESE_SCRIPT_H
