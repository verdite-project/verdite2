#ifndef KF_TEXT_WORKBOOK_H
#define KF_TEXT_WORKBOOK_H

// The Retranslation's workbook, KF2_retranslation.ods, for a translator to try
// their changes in the game: its "Mod EN" column over the built-in words, by
// main's rules. Its Movies and Encyclopedia sheets are not for this port.

#include <kf/text/program_reader.h>
#include <kf/text/retranslation.h>
#include <kf/text/spreadsheet.h>

#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace kf::text {
struct Workbook {
    RetranslatedText text;          // built in where a cell is blank or does not fit
    std::vector<std::string> notes; // what was not taken, and why
};
// The workbook names a menu's words by where they are in the US GAME.EXE.
[[nodiscard]] Workbook read_workbook(std::span<const Sheet> sheets, const ProgramImage &us_game);

// The .ods in the folder, the one named like "retranslation" if there are
// several; "" when there is none.
[[nodiscard]] std::filesystem::path find_workbook(const std::filesystem::path &folder);
} // namespace kf::text

#endif // KF_TEXT_WORKBOOK_H
