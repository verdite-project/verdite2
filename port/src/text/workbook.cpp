#include <kf/text/font_characters.h>
#include <kf/text/menu_text.h>
#include <kf/text/picture_text.h>
#include <kf/text/workbook.h>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <optional>
#include <system_error>

namespace kf::text {
namespace {
constexpr std::string_view new_words = "Mod EN";

// One row, by the names in the sheet's first.
class NamedRow {
public:
    NamedRow(const Sheet::Row &names, const Sheet::Row &cells) : names_(&names), cells_(&cells) {}
    // Without the blanks around it; "" when the sheet has no such column.
    [[nodiscard]] std::string cell(std::string_view column) const {
        const auto at = std::ranges::find_if(*names_, [&](const std::string &name) { return trimmed(name) == column; });
        const auto index = static_cast<std::size_t>(at - names_->begin());
        return at != names_->end() && index < cells_->size() ? std::string(trimmed((*cells_)[index])) : "";
    }

private:
    static std::string_view trimmed(std::string_view text) {
        constexpr std::string_view blanks = " \t\r\n";
        const std::size_t first = text.find_first_not_of(blanks);
        return first == std::string_view::npos ? "" : text.substr(first, text.find_last_not_of(blanks) - first + 1);
    }
    const Sheet::Row *names_, *cells_;
};

void replace_all(std::string &text, std::string_view from, std::string_view to) {
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size()))
        text.replace(at, from.size(), to);
}

// A cell's words for the game: the fonts have no curly quotes, and nothing ends a line.
std::string cleaned(std::string text) {
    for (const auto &[curly, straight] :
         {std::pair{"\u2018", "'"}, {"\u2019", "'"}, {"\u201C", "\""}, {"\u201D", "\""}})
        replace_all(text, curly, straight);
    std::string clean;
    for (std::size_t at = 0; at <= text.size();) {
        const std::size_t end = std::min(text.find('\n', at), text.size());
        const std::string_view line = std::string_view(text).substr(at, end - at);
        clean.append(line.substr(0, line.find_last_not_of(" \t\r") + 1));
        if (end < text.size())
            clean.push_back('\n');
        at = end + 1;
    }
    return clean;
}

template <typename Number> std::optional<Number> whole(std::string_view text, int base) {
    Number value{};
    const char *const start = text.data(), *const end = start + text.size();
    const auto read = std::from_chars(start, end, value, base);
    return read.ec == std::errc{} && read.ptr == end ? std::optional(value) : std::nullopt;
}

struct WordLimits {
    std::u16string_view letters; // the font's
    std::size_t longest = std::u16string::npos;
};

class WorkbookReader {
public:
    WorkbookReader(std::span<const Sheet> sheets, const ProgramImage &us_game) : sheets_(sheets), us_game_(us_game) {}

    Workbook read() {
        each_row("Messages", [this](const NamedRow &row) { picture(row); });
        each_row("Menus & Names", [this](const NamedRow &row) {
            if (row.cell("Kind") == "Code")
                label_in_code(row);
            else
                label_in_program(row);
        });
        each_row("Messages in play", [this](const NamedRow &row) { message(row); });
        return std::move(made_);
    }

private:
    template <typename Each> void each_row(std::string_view name, Each each) {
        const auto sheet = std::ranges::find(sheets_, name, &Sheet::name);
        if (sheet == sheets_.end() || sheet->rows.empty()) {
            note("no \"" + std::string(name) + "\" sheet", "its built-in words are kept");
            return;
        }
        for (const Sheet::Row &cells : std::span(sheet->rows).subspan(1))
            each(NamedRow(sheet->rows.front(), cells));
    }

    void note(std::string where, std::string_view what) {
        made_.notes.push_back(std::move(where.append(": ").append(what)));
    }

    // The row's new words when they can be used.
    std::optional<std::u16string> words(const NamedRow &row, const std::string &where, const WordLimits &limits) {
        const std::string text = cleaned(row.cell(new_words));
        if (text.empty()) {
            note(where, "Mod EN is blank; the built-in words are kept");
            return std::nullopt;
        }
        std::u16string words = font_characters(text);
        if (words.size() > limits.longest) {
            note(where, "\"" + text + "\" is over " + std::to_string(limits.longest) +
                            " letters; the built-in words are kept");
            return std::nullopt;
        }
        const auto drawn = [](char16_t c) {
            return c == u' ' || c == u'\n' || picture_letters.find(c) != picture_letters.npos;
        };
        if (!std::ranges::all_of(words, drawn))
            note(where, "\"" + text + "\" has a character the fonts do not");
        return words;
    }

    // "T0" is TALK.T's first picture, "I143" one of ITEM.T's.
    void picture(const NamedRow &row) {
        const std::string key = row.cell("Key");
        if (key.empty())
            return;
        const std::string where = "Messages " + key;
        const auto entry = whole<int>(std::string_view(key).substr(1), 10);
        const int archive = key[0] == 'T' ? talk_archive : item_archive;
        if (!entry || (key[0] != 'T' && key[0] != 'I') || !made_.text.picture(archive, *entry)) {
            note(where, "the game has no such message");
            return;
        }
        if (auto text = words(row, where, {picture_letters}))
            made_.text.set_picture(archive, *entry, *std::move(text));
    }

    // A label the game puts together as it draws, named by its US words.
    void label_in_code(const NamedRow &row) {
        constexpr std::size_t longest = 11;
        const std::string us = row.cell("Current US");
        if (us.empty() || row.cell(new_words).empty() || cleaned(row.cell(new_words)) == us)
            return;
        const std::string where = "Menus & Names " + us;
        auto text = words(row, where, {menu_letters, longest});
        if (text && !made_.text.set_label(font_characters(us), LabelPlace::elsewhere, *std::move(text)))
            note(where, "the game has no such label");
    }

    // A label the program keeps, named by its address.
    void label_in_program(const NamedRow &row) {
        constexpr std::size_t longest = menu_label_cells - 1;
        // ACCESS MEMORYCARD, whose Japanese is unclear there: the US words stay, as on main.
        constexpr u32 left_alone = 0x80065764;
        std::string address = row.cell("US address");
        if (address.starts_with("0x") || address.starts_with("0X"))
            address.erase(0, 2);
        const auto at = whole<u32>(address, 16);
        if (!at || *at == left_alone)
            return;
        const std::u16string us = label_at(*at);
        if (us == u"A") // four different items on the US disc, which cannot be told apart by it
            return;
        const std::string where = "Menus & Names 0x" + address;
        if (!made_.text.label(us, LabelPlace::window)) {
            note(where, "the game has no such label");
            return;
        }
        auto text = words(row, where, {menu_letters, longest});
        if (!text)
            return;
        const auto [first, is_first] = labels_read_.emplace(us, *text);
        if (is_first)
            made_.text.set_label(us, LabelPlace::window, *std::move(text));
        else if (first->second != *text)
            note(where, "the game has these words twice, and the first row's are used for both");
    }

    // Without the spaces around it.
    std::u16string label_at(u32 address) const {
        std::u16string label;
        for (u32 i = 0; i < menu_label_cells; ++i) {
            const auto cell = us_game_.byte_at(address + i);
            const auto letter = cell == menu_space_cell ? u' ' : menu_character(cell.value_or(0xFF)).value_or(u'\0');
            if (letter == u'\0')
                break;
            label.push_back(letter);
        }
        label.erase(label.find_last_not_of(u' ') + 1);
        return label.erase(0, std::min(label.find_first_not_of(u' '), label.size()));
    }

    void message(const NamedRow &row) {
        const std::string key = row.cell("Key");
        const auto index =
            key.starts_with('H') ? whole<std::size_t>(std::string_view(key).substr(1), 10) : std::nullopt;
        if (!index)
            return;
        const std::string where = "Messages in play " + key;
        if (*index >= hud_message_count)
            note(where, "the game has no such message");
        else if (auto text = words(row, where, {menu_letters}))
            made_.text.set_message(*index, *std::move(text));
    }

    std::span<const Sheet> sheets_;
    const ProgramImage &us_game_;
    Workbook made_;
    std::map<std::u16string, std::u16string> labels_read_;
};
} // namespace

Workbook read_workbook(std::span<const Sheet> sheets, const ProgramImage &us_game) {
    return WorkbookReader(sheets, us_game).read();
}

std::filesystem::path find_workbook(const std::filesystem::path &folder) {
    std::vector<std::filesystem::path> found;
    std::error_code error;
    for (std::filesystem::directory_iterator at(folder, error), end; !error && at != end; at.increment(error)) {
        const std::string name = at->path().filename().string();
        if (at->path().extension() == ".ods" && !name.starts_with('.') && !name.starts_with('~')) // an editor's own
            found.push_back(at->path());
    }
    std::ranges::sort(found);
    const auto named = std::ranges::find_if(found, [](const std::filesystem::path &path) {
        std::string name = path.filename().string();
        std::ranges::transform(name, name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return name.find("retranslation") != std::string::npos;
    });
    if (named != found.end())
        return *named;
    return found.empty() ? std::filesystem::path{} : found.front();
}
} // namespace kf::text
