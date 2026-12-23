#include <kf/text/spreadsheet.h>

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <optional>

namespace kf::text {
namespace {
constexpr int most_columns = 64;
constexpr int most_spaces = 1000;                       // in one text:s
constexpr std::size_t most_text = std::size_t{1} << 27; // held in all, a cell itself counted

constexpr std::string_view blanks = " \t\r\n";

void append_utf8(std::string &to, std::uint32_t code) {
    const auto put = [&to](std::uint32_t byte) { to.push_back(static_cast<char>(byte)); };
    if (code < 0x80) {
        put(code);
    } else if (code < 0x800) {
        put(0xC0 | code >> 6);
        put(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        put(0xE0 | code >> 12);
        put(0x80 | (code >> 6 & 0x3F));
        put(0x80 | (code & 0x3F));
    } else if (code < 0x110000) {
        put(0xF0 | code >> 18);
        put(0x80 | (code >> 12 & 0x3F));
        put(0x80 | (code >> 6 & 0x3F));
        put(0x80 | (code & 0x3F));
    }
}

template <typename Number> std::optional<Number> number_in(std::string_view text, int base) {
    Number value{};
    const char *const start = text.data(), *const end = start + text.size();
    const auto read = std::from_chars(start, end, value, base);
    return read.ec == std::errc{} && read.ptr == end ? std::optional(value) : std::nullopt;
}

// The character an entity ("amp", "#x2019") stands for.
std::optional<std::uint32_t> entity(std::string_view name) {
    struct Named {
        std::string_view name;
        char character;
    };
    constexpr Named named[] = {{"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''}};
    for (const Named &known : named)
        if (known.name == name)
            return static_cast<std::uint32_t>(known.character);
    if (name.starts_with("#x") || name.starts_with("#X"))
        return number_in<std::uint32_t>(name.substr(2), 16);
    return name.starts_with('#') ? number_in<std::uint32_t>(name.substr(1), 10) : std::nullopt;
}

void append_decoded(std::string &to, std::string_view xml) {
    constexpr std::size_t longest_entity = 12;
    while (!xml.empty()) {
        const std::size_t plain = std::min(xml.find('&'), xml.size());
        to.append(xml.substr(0, plain));
        xml.remove_prefix(plain);
        if (xml.empty())
            return;
        const std::size_t end = xml.substr(0, longest_entity).find(';');
        const auto code = end == std::string_view::npos ? std::nullopt : entity(xml.substr(1, end - 1));
        if (code)
            append_utf8(to, *code);
        else
            to.push_back('&');
        xml.remove_prefix(code ? end + 1 : 1);
    }
}

struct Tag {
    std::string_view name;
    std::string_view attributes;
    bool opens = false; // <a/> both opens and closes
    bool closes = false;
};

// xml from a '<' to its '>', which a quoted value may hold too; npos when it never ends.
std::size_t tag_end(std::string_view xml) {
    char quote = 0;
    for (std::size_t i = 1; i < xml.size(); ++i) {
        const char c = xml[i];
        if (quote != 0) {
            if (c == quote)
                quote = 0;
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '>') {
            return i;
        }
    }
    return std::string_view::npos;
}

// inside is what is between the brackets.
Tag read_tag(std::string_view inside) {
    Tag tag{{}, {}, true, false};
    if (inside.starts_with('/')) {
        tag = {{}, {}, false, true};
        inside.remove_prefix(1);
    } else if (inside.ends_with('/')) {
        tag.closes = true;
        inside.remove_suffix(1);
    }
    const std::size_t name = std::min(inside.find_first_of(blanks), inside.size());
    tag.name = inside.substr(0, name);
    tag.attributes = inside.substr(name);
    return tag;
}

std::optional<std::string> attribute(const Tag &tag, std::string_view name) {
    std::string_view rest = tag.attributes;
    while (true) {
        rest.remove_prefix(std::min(rest.find_first_not_of(blanks), rest.size()));
        const std::size_t equals = rest.find('=');
        if (equals == std::string_view::npos)
            return std::nullopt;
        const std::string_view found = rest.substr(0, std::min(rest.find_first_of(" \t\r\n="), equals));
        rest.remove_prefix(equals + 1);
        rest.remove_prefix(std::min(rest.find_first_not_of(blanks), rest.size()));
        const std::size_t close = rest.empty() ? std::string_view::npos : rest.find(rest.front(), 1);
        if (close == std::string_view::npos)
            return std::nullopt;
        if (found == name) {
            std::string value;
            append_decoded(value, rest.substr(1, close - 1));
            return value;
        }
        rest.remove_prefix(close + 1);
    }
}

int count_attribute(const Tag &tag, std::string_view name) {
    return std::max(number_in<int>(attribute(tag, name).value_or(""), 10).value_or(1), 1);
}

class SheetReader {
public:
    void text(std::string_view xml) {
        if (in_paragraph_ && comments_ == 0)
            append_decoded(cell_, xml);
    }
    void tag(const Tag &tag) {
        if (tag.name == "office:annotation") // has paragraphs of its own
            comments_ = std::max(comments_ + (tag.opens ? 1 : 0) - (tag.closes ? 1 : 0), 0);
        if (comments_ > 0)
            return;
        if (tag.name == "table:table" && tag.opens)
            sheets_.push_back({attribute(tag, "table:name").value_or(""), {}});
        else if (tag.name == "table:table-row")
            row(tag);
        else if (tag.name == "table:table-cell" || tag.name == "table:covered-table-cell")
            cell(tag);
        else if (in_cell_)
            inside_cell(tag);
    }
    [[nodiscard]] bool full() const { return held_ > most_text; }
    std::vector<Sheet> take() { return std::move(sheets_); }

private:
    void row(const Tag &tag) {
        if (tag.opens)
            row_.clear();
        if (!tag.closes || sheets_.empty())
            return;
        while (!row_.empty() && row_.back().empty())
            row_.pop_back();
        if (!row_.empty())
            sheets_.back().rows.push_back(std::move(row_));
        row_.clear();
    }
    void cell(const Tag &tag) {
        if (tag.opens) {
            cell_.clear();
            in_cell_ = true;
            in_paragraph_ = false;
            paragraphs_ = 0;
            repeats_ = std::min(count_attribute(tag, "table:number-columns-repeated"), most_columns);
        }
        if (!tag.closes)
            return;
        for (int i = 0; i < repeats_ && std::ssize(row_) < most_columns; ++i) {
            row_.push_back(cell_);
            held_ += sizeof(std::string) + cell_.size();
        }
        in_cell_ = in_paragraph_ = false;
    }
    void inside_cell(const Tag &tag) {
        if (tag.name == "text:p" || tag.name == "text:h") {
            if (tag.opens && paragraphs_++ > 0)
                cell_.push_back('\n');
            in_paragraph_ = !tag.closes;
        } else if (in_paragraph_ && tag.opens) {
            if (tag.name == "text:s")
                cell_.append(static_cast<std::size_t>(std::min(count_attribute(tag, "text:c"), most_spaces)), ' ');
            else if (tag.name == "text:tab")
                cell_.push_back('\t');
            else if (tag.name == "text:line-break")
                cell_.push_back('\n');
        }
    }

    std::vector<Sheet> sheets_;
    Sheet::Row row_;
    std::string cell_;
    bool in_cell_ = false, in_paragraph_ = false;
    int paragraphs_ = 0, repeats_ = 1;
    int comments_ = 0; // deep
    std::size_t held_ = 0;
};
} // namespace

std::vector<Sheet> read_sheets(std::string_view content_xml) {
    constexpr std::string_view comment = "<!--", comment_end = "-->";
    SheetReader reader;
    while (!content_xml.empty() && !reader.full()) {
        const std::size_t text = std::min(content_xml.find('<'), content_xml.size());
        reader.text(content_xml.substr(0, text));
        content_xml.remove_prefix(text);
        const bool is_comment = content_xml.starts_with(comment);
        const std::size_t end = is_comment ? content_xml.find(comment_end) : tag_end(content_xml);
        if (end == std::string_view::npos)
            break;
        const std::string_view inside = is_comment ? "!" : content_xml.substr(1, end - 1);
        if (!inside.starts_with('?') && !inside.starts_with('!'))
            reader.tag(read_tag(inside));
        content_xml.remove_prefix(end + (is_comment ? comment_end.size() : 1));
    }
    return reader.take();
}
} // namespace kf::text
