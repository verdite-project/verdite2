#include <kf/text/character_map.h>

#include <cJSON.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>

namespace kf::text {
namespace {
struct JsonDeleter {
    void operator()(cJSON *json) const { cJSON_Delete(json); }
};
using Json = std::unique_ptr<cJSON, JsonDeleter>;

// JSON a person edited: "a": 1, } reads as "a": 1 }.
Json parse_loosely(std::string_view text) {
    std::string strict;
    bool quoted = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quoted && c == '\\' && i + 1 < text.size()) {
            strict.append(text.substr(i++, 2));
            continue;
        }
        if (c == '"')
            quoted = !quoted;
        if (!quoted && (c == '}' || c == ']')) {
            const std::size_t last = strict.find_last_not_of(" \t\r\n");
            if (last != std::string::npos && strict[last] == ',')
                strict.erase(last, 1);
        }
        strict += c;
    }
    return Json(cJSON_Parse(strict.c_str()));
}

// UTF-8 to the 16-bit characters the fonts use; a character past them, or a
// broken one, ends it.
std::u16string characters(std::string_view utf8) {
    std::u16string text;
    for (std::size_t i = 0; i < utf8.size();) {
        const auto byte = [&](std::size_t at) { return static_cast<u8>(at < utf8.size() ? utf8[at] : 0); };
        const u8 lead = byte(i);
        if (lead < 0x80) {
            text += static_cast<char16_t>(lead);
            i += 1;
        } else if ((lead & 0xE0) == 0xC0 && (byte(i + 1) & 0xC0) == 0x80) {
            text += static_cast<char16_t>(((lead & 0x1F) << 6) | (byte(i + 1) & 0x3F));
            i += 2;
        } else if ((lead & 0xF0) == 0xE0 && (byte(i + 1) & 0xC0) == 0x80 && (byte(i + 2) & 0xC0) == 0x80) {
            text += static_cast<char16_t>(((lead & 0x0F) << 12) | ((byte(i + 1) & 0x3F) << 6) | (byte(i + 2) & 0x3F));
            i += 3;
        } else {
            break;
        }
    }
    return text;
}

// ---- the picture ----

struct Cell {
    int x, y, width, height;
};
struct LetterCell {
    char16_t letter;
    Cell cell;
};
constexpr int most_cell_pixels = 64; // a side; more is not a letter

Rgb pixel_at(const RgbImage &image, int x, int y) {
    if (x < 0 || y < 0 || x >= image.width || y >= image.height)
        return {0, 0, 0};
    const std::size_t at = 3 * ((static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width)) +
                                static_cast<std::size_t>(x));
    return {image.pixels[at], image.pixels[at + 1], image.pixels[at + 2]};
}

// The frames' green, or the blue ticks on their sides.
bool is_frame(const RgbImage &image, int x, int y) {
    const Rgb colour = pixel_at(image, x, y);
    return colour.red < 40 && colour.green > 120 && colour.blue >= 30 && colour.blue <= 230;
}

// The insides of the frames, in reading order.
std::vector<Cell> framed_cells(const RgbImage &image) {
    constexpr int least_side = 3, same_row = 3;
    std::vector<Cell> cells;
    for (int y = 0; y < image.height; ++y)
        for (int x = 0; x < image.width; ++x) {
            const bool corner = is_frame(image, x, y) && !is_frame(image, x - 1, y) && !is_frame(image, x, y - 1) &&
                                is_frame(image, x + 1, y) && is_frame(image, x, y + 1);
            if (!corner)
                continue;
            int right = x, bottom = y;
            while (is_frame(image, right + 1, y))
                ++right;
            while (is_frame(image, x, bottom + 1))
                ++bottom;
            if (right - x >= least_side && bottom - y >= least_side && is_frame(image, right, bottom))
                cells.push_back({x + 1, y + 1, right - x - 1, bottom - y - 1});
        }
    // Rows first: cells found within a few lines of the row's first are in it.
    for (auto row = cells.begin(); row != cells.end();) {
        const int top = row->y;
        const auto next = std::find_if(row, cells.end(), [&](const Cell &cell) { return cell.y - top >= same_row; });
        std::sort(row, next, [](const Cell &a, const Cell &b) { return a.x < b.x; });
        row = next;
    }
    return cells;
}

int whole(const cJSON *object, const char *key) {
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(object, key);
    return cJSON_IsNumber(item) ? item->valueint : -1;
}

std::vector<LetterCell> listed_cells(std::string_view positions_json) {
    std::vector<LetterCell> cells;
    const Json root = parse_loosely(positions_json);
    const cJSON *letters = root ? cJSON_GetObjectItemCaseSensitive(root.get(), "letters") : nullptr;
    const cJSON *entry = nullptr;
    cJSON_ArrayForEach(entry, letters) {
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(entry, "char");
        const std::u16string letter = cJSON_IsString(name) ? characters(name->valuestring) : u"";
        const Cell cell{whole(entry, "x"), whole(entry, "y"), whole(entry, "w"), whole(entry, "h")};
        if (letter.size() == 1 && cell.x >= 0 && cell.y >= 0)
            cells.push_back({letter.front(), cell});
    }
    return cells;
}

u8 ink_of(const Rgb &colour, const MapFormat &format) {
    constexpr int faintest_ink = 12, darkest_colour = 8;
    const int brightest = std::max({colour.red, colour.green, colour.blue});
    if (format.menu_palette)
        return brightest < darkest_colour ? 0 : nearest_colour(*format.menu_palette, colour);
    return static_cast<u8>(brightest < faintest_ink ? 0 : brightest);
}

Glyph read_glyph(const RgbImage &image, const Cell &cell, const MapFormat &format) {
    Glyph glyph{cell.width, cell.height, {}};
    for (int y = 0; y < cell.height; ++y)
        for (int x = 0; x < cell.width; ++x)
            glyph.pixels.push_back(ink_of(pixel_at(image, cell.x + x, cell.y + y), format));
    return glyph;
}

Rgb colour_of(u8 ink, const Palette *menu_palette) {
    if (ink == 0)
        return {0, 0, 0};
    return menu_palette ? rgb_of((*menu_palette)[ink & 15]) : Rgb{ink, ink, ink};
}

void paint_glyph(RgbImage &image, const Cell &cell, const Glyph &glyph, const Palette *menu_palette) {
    const int right = std::min(cell.x + std::min(cell.width, glyph.width), image.width);
    const int bottom = std::min(cell.y + std::min(cell.height, glyph.height), image.height);
    for (int y = cell.y; y < bottom; ++y)
        for (int x = cell.x; x < right; ++x) {
            const Rgb colour = colour_of(glyph.at(x - cell.x, y - cell.y), menu_palette);
            const std::size_t at = 3 * ((static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width)) +
                                        static_cast<std::size_t>(x));
            image.pixels[at] = static_cast<u8>(colour.red);
            image.pixels[at + 1] = static_cast<u8>(colour.green);
            image.pixels[at + 2] = static_cast<u8>(colour.blue);
        }
}

// ---- the spacing ----

constexpr double most_pixels = 64; // more is a mistake, not a spacing
std::optional<int> pixels_of(const cJSON *item) {
    if (!cJSON_IsNumber(item) || std::fabs(item->valuedouble) > most_pixels)
        return std::nullopt;
    return static_cast<int>(item->valuedouble);
}

void read_pixels(const cJSON *root, const char *key, int &pixels) {
    if (const auto stored = pixels_of(cJSON_GetObjectItemCaseSensitive(root, key)))
        pixels = *stored;
}

std::map<std::u16string, int> read_table(const cJSON *root, const char *key, std::size_t letters) {
    std::map<std::u16string, int> table;
    const cJSON *item = nullptr;
    cJSON_ArrayForEach(item, cJSON_GetObjectItemCaseSensitive(root, key)) {
        const std::u16string name = item->string ? characters(item->string) : u"";
        if (const auto stored = pixels_of(item); stored && name.size() == letters)
            table[name] = *stored;
    }
    return table;
}

std::map<char16_t, int> read_letters(const cJSON *root, const char *key) {
    std::map<char16_t, int> letters;
    for (const auto &[name, pixels] : read_table(root, key, 1))
        letters[name[0]] = pixels;
    return letters;
}
} // namespace

std::optional<GlyphMap> read_character_map(const RgbImage &image, std::string_view positions_json,
                                           const MapFormat &format) {
    if (image.width <= 0 || image.height <= 0 ||
        image.pixels.size() != 3 * static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height))
        return std::nullopt;
    std::vector<LetterCell> letters;
    if (const std::vector<Cell> cells = framed_cells(image); cells.size() == format.letters.size())
        for (std::size_t i = 0; i < cells.size(); ++i)
            letters.push_back({format.letters[i], cells[i]});
    else
        letters = listed_cells(positions_json);

    GlyphMap glyphs;
    for (const auto &[letter, cell] : letters) {
        if (cell.width <= 0 || cell.height <= 0 || cell.width > most_cell_pixels || cell.height > most_cell_pixels)
            continue;
        Glyph glyph = read_glyph(image, cell, format);
        if (std::ranges::any_of(glyph.pixels, [](u8 pixel) { return pixel != 0; }))
            glyphs.insert_or_assign(letter, std::move(glyph));
    }
    if (glyphs.empty())
        return std::nullopt;
    return glyphs;
}

RgbImage paint_character_map(RgbImage blank, std::string_view positions_json, const GlyphMap &glyphs,
                             const Palette *menu_palette) {
    for (const auto &[letter, cell] : listed_cells(positions_json))
        if (const auto found = glyphs.find(letter); found != glyphs.end())
            paint_glyph(blank, cell, found->second, menu_palette);
    return blank;
}

std::optional<SpacingRules> read_spacing(std::string_view json, SpacingRules defaults) {
    const Json root = parse_loosely(json);
    if (!root || !cJSON_IsObject(root.get()))
        return std::nullopt;
    SpacingRules rules = std::move(defaults);
    read_pixels(root.get(), "gap", rules.gap);
    read_pixels(root.get(), "space", rules.space);
    read_pixels(root.get(), "maxKern", rules.max_kern);
    read_pixels(root.get(), "lineGap", rules.line_gap);
    rules.advance = read_letters(root.get(), "advance");
    rules.left = read_letters(root.get(), "left");
    rules.clear = read_letters(root.get(), "clear");
    rules.kern.clear();
    for (const auto &[pair, pixels] : read_table(root.get(), "kern", 2))
        rules.kern[{pair[0], pair[1]}] = pixels;
    return rules;
}
} // namespace kf::text
