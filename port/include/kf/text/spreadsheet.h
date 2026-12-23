#ifndef KF_TEXT_SPREADSHEET_H
#define KF_TEXT_SPREADSHEET_H

// An OpenDocument spreadsheet's cells, from its content.xml: as much of the
// format as a workbook of words needs. The file may be anyone's, so what it can
// make this hold is bounded.

#include <string>
#include <string_view>
#include <vector>

namespace kf::text {
struct Sheet {
    using Row = std::vector<std::string>; // UTF-8, without the empty cells at its end
    std::string name;
    std::vector<Row> rows; // without the empty ones
};
// Each cell as the spreadsheet shows it: its paragraphs on lines of their own,
// repeated cells and spaces written out, comments left out. No sheets when it is
// not such a file.
[[nodiscard]] std::vector<Sheet> read_sheets(std::string_view content_xml);
} // namespace kf::text

#endif // KF_TEXT_SPREADSHEET_H
