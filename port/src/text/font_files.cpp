#include <kf/text/character_map.h>
#include <kf/text/font_files.h>

#include <SDL3/SDL.h>

#include <array>
#include <cstdio>
#include <fstream>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <system_error>

namespace kf::text {
namespace {
namespace fs = std::filesystem;

// The port's own fonts (port/fonts).
constexpr u8 dialogue_map[] = {
#embed "../../fonts/dialogue.png"
};
constexpr u8 dialogue_positions[] = {
#embed "../../fonts/dialogue.json"
};
constexpr u8 dialogue_spacing[] = {
#embed "../../fonts/dialogue_spacing.json"
};
constexpr u8 dialogue_template[] = {
#embed "../../fonts/dialogue_template.png"
};
constexpr u8 sign_map[] = {
#embed "../../fonts/sign.png"
};
constexpr u8 sign_positions[] = {
#embed "../../fonts/sign.json"
};
constexpr u8 sign_spacing[] = {
#embed "../../fonts/sign_spacing.json"
};
constexpr u8 sign_template[] = {
#embed "../../fonts/sign_template.png"
};
constexpr u8 menu_map[] = {
#embed "../../fonts/menu.png"
};
constexpr u8 menu_positions[] = {
#embed "../../fonts/menu.json"
};
constexpr u8 menu_spacing[] = {
#embed "../../fonts/menu_spacing.json"
};
constexpr u8 menu_template[] = {
#embed "../../fonts/menu_template.png"
};

constexpr const char *map_suffix = ".png";
constexpr const char *positions_suffix = ".json";
constexpr const char *spacing_suffix = "_spacing.json";
constexpr const char *template_suffix = "_template.png";

struct FontSource {
    const char *name;
    int cell_width, cell_height;
    std::u16string_view letters;
    SpacingRules spacing;
    std::span<const u8> own_map, own_positions, own_spacing, own_template;
};

#define KF_TEXT_LETTERS                                                                                                \
    u"!\"#%&'()*+,-./0123456789:;=?ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz←→"
constexpr std::u16string_view picture_letters = KF_TEXT_LETTERS;
constexpr std::u16string_view menu_letters = KF_TEXT_LETTERS u"■";
#undef KF_TEXT_LETTERS

SpacingRules spacing_rules(int gap, int space, int line_gap) {
    SpacingRules rules;
    rules.gap = gap;
    rules.space = space;
    rules.line_gap = line_gap;
    return rules;
}

FontSource dialogue_source() {
    return {"dialogue",         8, 14, picture_letters, spacing_rules(1, 4, 1), dialogue_map, dialogue_positions,
            dialogue_spacing, dialogue_template};
}
FontSource sign_source() {
    return {"sign",       9, 18, picture_letters, spacing_rules(2, 6, 2), sign_map, sign_positions,
            sign_spacing, sign_template};
}
FontSource menu_source() {
    return {"menu",       8, 15, menu_letters, spacing_rules(1, 5, 0), menu_map, menu_positions,
            menu_spacing, menu_template};
}

std::string_view text_of(std::span<const u8> bytes) {
    return {reinterpret_cast<const char *>(bytes.data()), bytes.size()}; // characters are bytes
}

struct SurfaceDeleter {
    void operator()(SDL_Surface *surface) const { SDL_DestroySurface(surface); }
};
using Surface = std::unique_ptr<SDL_Surface, SurfaceDeleter>;

std::optional<RgbImage> read_png(std::span<const u8> file) {
    constexpr int widest = 4096; // a character map is far smaller
    SDL_IOStream *stream = SDL_IOFromConstMem(file.data(), file.size());
    if (!stream)
        return std::nullopt;
    const Surface png(SDL_LoadPNG_IO(stream, true));
    const Surface rgb(png ? SDL_ConvertSurface(png.get(), SDL_PIXELFORMAT_RGB24) : nullptr);
    if (!rgb || rgb->w > widest || rgb->h > widest)
        return std::nullopt;
    RgbImage image{rgb->w, rgb->h, {}};
    const auto *pixels = static_cast<const u8 *>(rgb->pixels);
    const auto row_bytes = static_cast<std::size_t>(rgb->w) * 3;
    for (int y = 0; y < rgb->h; ++y) {
        const auto *row = pixels + (static_cast<std::size_t>(y) * static_cast<std::size_t>(rgb->pitch));
        image.pixels.insert(image.pixels.end(), row, row + row_bytes);
    }
    return image;
}

std::optional<std::string> read_file(const fs::path &path) {
    constexpr std::uintmax_t largest = 1 << 20;
    std::error_code error;
    if (const std::uintmax_t size = fs::file_size(path, error); error || size == 0 || size > largest)
        return std::nullopt;
    std::ifstream file(path, std::ios::binary);
    std::ostringstream bytes;
    bytes << file.rdbuf();
    return file && bytes ? std::optional(bytes.str()) : std::nullopt;
}

fs::path file_of(const fs::path &folder, const FontSource &source, const char *suffix) {
    return folder / (std::string(source.name) + suffix);
}

// The port's own files for the font, over any there. What went wrong, or nothing.
std::optional<std::string> write_own(const fs::path &folder, const FontSource &source) {
    std::error_code error;
    fs::create_directories(folder, error); // a failure shows when the files are written
    struct Own {
        const char *suffix;
        std::span<const u8> bytes;
    };
    const std::array<Own, 4> own = {{{map_suffix, source.own_map},
                                     {positions_suffix, source.own_positions},
                                     {spacing_suffix, source.own_spacing},
                                     {template_suffix, source.own_template}}};
    for (const auto &[suffix, bytes] : own) {
        std::ofstream file(file_of(folder, source, suffix), std::ios::binary | std::ios::trunc);
        file << text_of(bytes);
        file.close();
        if (file.fail())
            return "cannot write " + file_of(folder, source, suffix).string();
    }
    return std::nullopt;
}

// The port's own files where the folder has no map for the font.
void write_missing(const fs::path &folder, const FontSource &source) {
    std::error_code error;
    if (fs::exists(file_of(folder, source, map_suffix), error) &&
        fs::exists(file_of(folder, source, positions_suffix), error))
        return;
    if (const auto problem = write_own(folder, source))
        std::fprintf(stderr, "kf2: fonts: %s\n", problem->c_str());
}

std::optional<GlyphMap> read_glyphs(std::string_view png, std::string_view positions, const MapFormat &format) {
    const auto image = read_png({reinterpret_cast<const u8 *>(png.data()), png.size()});
    return image ? read_character_map(*image, positions, format) : std::nullopt;
}

GlyphMap glyphs_of(const fs::path &folder, const FontSource &source, const MapFormat &format) {
    const auto map = read_file(file_of(folder, source, map_suffix));
    const auto positions = read_file(file_of(folder, source, positions_suffix));
    if (map)
        if (auto glyphs = read_glyphs(*map, positions.value_or(""), format))
            return *std::move(glyphs);
    std::fprintf(stderr, "kf2: fonts: %s cannot be read; the port's own is used\n",
                 file_of(folder, source, map_suffix).string().c_str());
    return read_glyphs(text_of(source.own_map), text_of(source.own_positions), format).value_or(GlyphMap{});
}

SpacingRules spacing_of(const fs::path &folder, const FontSource &source) {
    const fs::path path = file_of(folder, source, spacing_suffix);
    const auto text = read_file(path);
    if (!text)
        return source.spacing;
    if (auto rules = read_spacing(*text, source.spacing))
        return *std::move(rules);
    std::fprintf(stderr, "kf2: fonts: %s is not JSON; the usual spacing is used\n", path.string().c_str());
    return source.spacing;
}

Font load_font(const fs::path &folder, const FontSource &source, const Palette *menu_palette) {
    write_missing(folder, source);
    return {source.cell_width, source.cell_height, glyphs_of(folder, source, {source.letters, menu_palette}),
            spacing_of(folder, source)};
}
} // namespace

Fonts load_fonts(const fs::path &folder, const Palette &menu_palette) {
    return {load_font(folder, dialogue_source(), nullptr), load_font(folder, sign_source(), nullptr),
            load_font(folder, menu_source(), &menu_palette)};
}

std::optional<std::string> restore_fonts(const fs::path &folder) {
    for (const FontSource &source : {dialogue_source(), sign_source(), menu_source()})
        if (auto problem = write_own(folder, source))
            return problem;
    return std::nullopt;
}
} // namespace kf::text
