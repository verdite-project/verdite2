#include <kf/platform/zip_entry.h>
#include <kf/psx/sdk.h>
#include <kf/text/font_files.h>
#include <kf/text/hud_text.h>
#include <kf/text/japanese_disc.h>
#include <kf/text/japanese_menu.h>
#include <kf/text/japanese_words.h>
#include <kf/text/letter_case.h>
#include <kf/text/lettering.h>
#include <kf/text/menu_text.h>
#include <kf/text/picture_reader.h>
#include <kf/text/retranslation.h>
#include <kf/text/text_hooks.h>
#include <kf/text/workbook.h>

#include "../runtime/runtime.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <string>

namespace kf {
namespace {
using namespace text;

// What the disc has, and the fonts: read once, at the first text drawn.
struct Lettering {
    IndexedImage menu_page; // the disc's own
    IndexedImage hud_page;
    std::array<std::u16string, hud_message_count> messages; // its short messages, in capitals
    Fonts fonts;
    std::optional<JapaneseLetters> japanese; // in a Japanese run whose menus can be
};

struct State {
    std::filesystem::path fonts_folder;
    TextOptions options;
    bool looked = false; // for the disc's pages, found or not
    std::optional<Lettering> lettering;
    std::optional<RetranslatedText> retranslation; // made at its first use
    bool pages_uploaded = false; // GAME has filled its text pages at least once
};
State state;

std::vector<u8> read_sectors(u32 lba, std::size_t sectors) {
    std::vector<u8> bytes(sectors * disc_sector_bytes);
    for (std::size_t i = 0; i < sectors; ++i)
        if (!psx::disc_read_sector(lba + static_cast<u32>(i), bytes.data() + (i * disc_sector_bytes)))
            return {};
    return bytes;
}

// An archive's entry; empty when it cannot be read.
std::vector<u8> read_entry(const char *archive, std::size_t entry) {
    u32 lba = 0, size = 0;
    if (!psx::disc_find(archive, &lba, &size))
        return {};
    const std::vector<u8> table = read_sectors(lba, 1);
    const auto span = archive_extent(table, entry);
    if (!span || (span->first + span->count) * disc_sector_bytes > size)
        return {};
    return read_sectors(lba + static_cast<u32>(span->first), span->count);
}

std::optional<IndexedImage> read_text_picture(PictureArchive archive, int entry) {
    const std::vector<u8> tim = read_entry(archive == PictureArchive::talk ? "CD\\COM\\TALK.T;1" : "CD\\COM\\ITEM.T;1",
                                           static_cast<std::size_t>(entry));
    const auto layout = tim_layout(tim);
    if (!layout)
        return std::nullopt;
    const std::span<const u8> bytes(tim);
    const std::size_t packed = static_cast<std::size_t>(layout->width) * static_cast<std::size_t>(layout->height) / 2;
    return IndexedImage{layout->width, layout->height, unpack_pixels(bytes.subspan(layout->pixels_at, packed)),
                        read_palette(bytes.subspan(layout->palette_at))};
}

Lettering *lettering() {
    if (state.looked)
        return state.lettering ? &*state.lettering : nullptr;
    state.looked = true;
    const std::vector<u8> pages = read_entry("CD\\COM\\FDAT.T;1", shared_pages_entry);
    auto menu_page = video_block(pages, menu_page_x, menu_page_y);
    auto hud_page = video_block(pages, hud_page_x, hud_page_y);
    if (!menu_page || !hud_page) {
        std::fprintf(stderr, "kf2: text: the disc's font was not found; its own lettering is used\n");
        return nullptr;
    }
    Fonts fonts = load_fonts(state.fonts_folder, menu_page->palette);
    std::optional<JapaneseLetters> japanese;
    if (const JapaneseGame *game = japanese_game(); game && game->script && game->font_page)
        japanese.emplace(*menu_page, *game->font_page);
    auto messages = read_hud_page(*hud_page);
    state.lettering.emplace(Lettering{*std::move(menu_page), *std::move(hud_page), std::move(messages),
                                      std::move(fonts), std::move(japanese)});
    return &*state.lettering;
}

// The lettering while the text is in the modern font.
const Lettering *modern() { return modern_lettering(state.options) ? lettering() : nullptr; }

// The Retranslation waits for the next start in a Japanese run.
bool retranslated(bool part) {
    return !japanese_game() && state.options.language == TextLanguage::retranslation && part;
}

// ---- a translator's workbook ----

std::filesystem::path workbook_folder() { return state.fonts_folder.parent_path() / "retranslation"; }

std::vector<u8> read_disc_file(const char *path) {
    u32 lba = 0, size = 0;
    if (!psx::disc_find(path, &lba, &size))
        return {};
    std::vector<u8> bytes = read_sectors(lba, (size + disc_sector_bytes - 1) / disc_sector_bytes);
    bytes.resize(std::min<std::size_t>(bytes.size(), size));
    return bytes;
}

// Nothing when the file is not a spreadsheet that can be read.
std::optional<Workbook> open_workbook(const std::filesystem::path &path) {
    constexpr std::size_t most_bytes = std::size_t{1} << 25; // far more than the whole script
    std::error_code error;
    if (const std::uintmax_t size = std::filesystem::file_size(path, error); error || size > most_bytes)
        return std::nullopt;
    std::ifstream file(path, std::ios::binary);
    const std::string zip{std::istreambuf_iterator<char>(file), {}};
    const auto content =
        read_zip_entry({reinterpret_cast<const u8 *>(zip.data()), zip.size()}, "content.xml", most_bytes);
    const std::vector<Sheet> sheets = content ? read_sheets(*content) : std::vector<Sheet>{};
    if (sheets.empty())
        return std::nullopt;
    return read_workbook(sheets, ProgramImage(read_disc_file("GAME.EXE;1")));
}

std::string described(const std::filesystem::path &path, const Workbook &workbook) {
    const int changed = workbook.text.differences_from(RetranslatedText{});
    std::string words = path.filename().string() + ": " + std::to_string(changed) + " entries differ from the built-in";
    if (!workbook.notes.empty())
        words += ", " + std::to_string(workbook.notes.size()) + " notes in notes.txt beside it";
    return words;
}

void write_notes(const std::filesystem::path &folder, const Workbook &workbook) {
    std::ofstream file(folder / "notes.txt", std::ios::trunc);
    for (const std::string &note : workbook.notes)
        file << note << '\n';
    file.close();
    if (file.fail())
        std::fprintf(stderr, "kf2: retranslation: notes.txt was not written\n");
}

// The workbook's words when there is one; what came of it.
std::string use_workbook() {
    const std::filesystem::path path = find_workbook(workbook_folder());
    if (path.empty())
        return "Put KF2_retranslation.ods in " + workbook_folder().string();
    auto workbook = open_workbook(path);
    if (!workbook)
        return path.filename().string() + " cannot be read";
    std::string came = described(path, *workbook);
    write_notes(workbook_folder(), *workbook);
    state.retranslation = std::move(workbook->text);
    return came;
}

const RetranslatedText &retranslation() {
    if (!state.retranslation) {
        state.retranslation.emplace();
        if (state.options.workbook_at_start && !find_workbook(workbook_folder()).empty())
            std::fprintf(stderr, "kf2: retranslation: %s\n", use_workbook().c_str());
    }
    return *state.retranslation;
}

LetterSpacing spacing_of(bool proportional) {
    return proportional ? LetterSpacing::proportional : LetterSpacing::fixed;
}

// ---- the pages in video memory ----

void upload(const IndexedImage &image, int x, int y) {
    std::vector<u_int> packed(image.pixels.size() / 8);
    pack_pixels(image.pixels, {reinterpret_cast<u8 *>(packed.data()), image.pixels.size() / 2});
    RECT place{static_cast<short>(x), static_cast<short>(y), static_cast<short>(image.width / 4),
               static_cast<short>(image.height)};
    LoadImage(&place, packed.data());
}

std::array<std::u16string, hud_message_count> message_words(const Lettering &own) {
    auto messages = own.messages;
    if (retranslated(state.options.retranslated_labels)) {
        return retranslation().messages();
    }
    if (state.options.normal_case)
        for (std::u16string &message : messages)
            message = message_in_normal_case(message);
    return messages;
}

void upload_modern_pages(const Lettering &own) {
    for (const PagePatch &patch :
         {menu_letters_patch(own.fonts.menu), menu_digits_patch(own.fonts.menu, own.menu_page)})
        upload(patch.image, menu_page_x + (patch.x / 4), menu_page_y + patch.y);
    if (japanese_game()) // the disc's own messages
        return;
    const auto words = message_words(own);
    if (std::ranges::any_of(words, &std::u16string::empty)) { // one could not be read: the disc's all stay
        upload(own.hud_page, hud_page_x, hud_page_y);
        return;
    }
    HudMessages messages{};
    std::ranges::copy(words, messages.begin());
    upload(letter_hud_page(messages, own.fonts.menu, own.menu_page.palette, own.hud_page.palette,
                           spacing_of(state.options.proportional_menus)),
           hud_page_x, hud_page_y);
}

void upload_disc_pages(const Lettering &own) {
    upload(own.menu_page, menu_page_x, menu_page_y);
    upload(own.hud_page, hud_page_x, hud_page_y);
}

// ---- what is drawn ----

std::optional<std::u16string> label_text(std::span<const u8> cells) {
    std::u16string label;
    for (const u8 cell : cells) {
        const auto character = menu_character(cell);
        if (!character)
            return std::nullopt;
        label += *character;
    }
    return label;
}

// The status page's Condition value, which the game right-aligns in ten cells.
constexpr std::size_t condition_cells = 10;
bool is_condition(std::u16string_view label) {
    constexpr std::array<std::u16string_view, 6> conditions = {u"  PARALYZE", u"     CURSE", u"      SLOW",
                                                               u"    POISON", u"      DARK", u"      GOOD"};
    return std::ranges::find(conditions, label) != conditions.end();
}

KfMenuLetter letter_of(const MenuLetter &letter) {
    KfMenuLetter drawn{};
    drawn.x = static_cast<short>(letter.x);
    drawn.u = static_cast<u8>((letter.cell % menu_cell_columns) * menu_cell_width);
    drawn.v = static_cast<u8>((letter.cell / menu_cell_columns) * menu_cell_height);
    drawn.width = menu_cell_width;
    drawn.height = menu_cell_height;
    return drawn;
}

// The label in the Retranslation's words, after the spaces it had.
std::optional<std::u16string> retranslated_words(const std::u16string &label, LabelSpaces spaces) {
    const std::size_t start = label.find_first_not_of(u' ');
    if (!retranslated(state.options.retranslated_labels) || start == std::u16string::npos)
        return std::nullopt;
    const std::size_t length = label.find_last_not_of(u' ') + 1 - start;
    const std::u16string *words =
        retranslation().label(std::u16string_view(label).substr(start, length),
                              spaces == LabelSpaces::align_right ? LabelPlace::window : LabelPlace::elsewhere);
    if (!words)
        return std::nullopt;
    const std::size_t indent =
        spaces == LabelSpaces::condition ? condition_cells - std::min(words->size(), condition_cells) : start;
    return std::u16string(indent, u' ').append(*words);
}

// ---- a Japanese run's labels ----

LatinSetting latin_setting(const Lettering &own) {
    if (!modern())
        return {};
    return {&own.fonts.menu, spacing_of(state.options.proportional_menus)};
}

// The letter in the menu font's page, copied there if it was not.
KfMenuLetter japanese_letter(JapaneseLetters &letters, const JapaneseMenuLetter &letter) {
    if (letter.source == LetterSource::us_font)
        return letter_of({static_cast<u8>(letter.cell), letter.x});
    const JapaneseLetters::Drawn drawn = letters.letter(letter.cell, VSync(-1));
    if (drawn.written)
        upload(letters.pixels(letter.cell), menu_page_x + (drawn.at.x / 4), menu_page_y + drawn.at.y);
    KfMenuLetter quad{};
    quad.x = static_cast<short>(letter.x);
    quad.u = static_cast<u8>(drawn.at.x);
    quad.v = static_cast<u8>(drawn.at.y);
    quad.width = quad.height = japanese_cell_size;
    return quad;
}

// The port's own words, after the spaces the English has.
std::optional<JapaneseLine> japanese_port_line(const PlacedLabel &label) {
    const auto text = label_text(label.cells);
    if (!text)
        return std::nullopt;
    const std::size_t start = text->find_first_not_of(u' ');
    if (start == std::u16string::npos)
        return std::nullopt;
    std::u16string english = text->substr(start, text->find_last_not_of(u' ') + 1 - start);
    std::ranges::transform(english, english.begin(), [](char16_t c) {
        return c >= u'a' && c <= u'z' ? static_cast<char16_t>(c - u'a' + u'A') : c;
    });
    const auto words = japanese_words(english);
    auto codes = words ? japanese_codes(*words) : std::nullopt;
    if (!codes)
        return std::nullopt;
    return JapaneseLine{label.x + (static_cast<int>(start) * menu_advance), {}, *std::move(codes)};
}

// The label's letters in Japanese; nothing for one with no Japanese.
std::optional<std::vector<KfMenuLetter>> japanese_letters_of(Lettering &own, const PlacedLabel &label) {
    const JapaneseGame *game = japanese_game();
    if (!own.japanese || !game || !game->script)
        return std::nullopt;
    std::vector<JapaneseLine> lines;
    if (const auto *known = game->script->lines(label))
        lines = *known;
    else if (auto line = japanese_port_line(label))
        lines.push_back(*std::move(line));
    else
        return std::nullopt;
    std::vector<KfMenuLetter> letters;
    for (const JapaneseLine &line : lines)
        for (const JapaneseMenuLetter &letter : lay_japanese(line.codes, latin_setting(own))) {
            KfMenuLetter drawn = japanese_letter(*own.japanese, letter);
            drawn.x = static_cast<short>(drawn.x + line.x.value_or(label.x) - label.x);
            drawn.y = static_cast<short>(line.y.value_or(label.y) - label.y);
            letters.push_back(drawn);
        }
    return letters;
}

PlacedLabel placed_label(const KfMenuLabel &label) {
    const unsigned char *end = std::find(label.codes, label.codes + menu_label_cells, 0xFF);
    return {label.x, label.y, {label.codes, end}};
}

std::vector<MenuLetter> letters_of(const Lettering &own, const std::u16string &label, KfLabelSpaces spaces) {
    LabelSpaces meaning = spaces == KF_LABEL_ALIGN_RIGHT ? LabelSpaces::align_right : LabelSpaces::indent;
    if (is_condition(label))
        meaning = LabelSpaces::condition;
    if (const auto words = retranslated_words(label, meaning))
        return lay_label(own.fonts.menu, *words, meaning, spacing_of(state.options.proportional_menus));
    return lay_label(own.fonts.menu, state.options.normal_case ? label_in_normal_case(label) : label, meaning,
                     spacing_of(state.options.proportional_menus));
}

// The label in English in the port's font; nothing to have GAME draw it.
std::optional<std::vector<KfMenuLetter>> english_letters_of(const PlacedLabel &label, KfLabelSpaces spaces) {
    const Lettering *own = modern();
    const auto text = own ? label_text(label.cells) : std::nullopt;
    if (!text)
        return std::nullopt;
    std::vector<KfMenuLetter> letters;
    for (const MenuLetter &letter : letters_of(*own, *text, spaces))
        letters.push_back(letter_of(letter));
    return letters;
}

// The words to letter a picture again with; nothing to show it as it is.
std::optional<std::u16string> words_of_picture(int archive, int entry, const IndexedImage &picture) {
    if (japanese_game()) // the pictures are the Japanese disc's
        return std::nullopt;
    if (retranslated(state.options.retranslated_pictures))
        if (const std::u16string *words = retranslation().picture(archive, entry))
            return *words;
    return state.options.pictures ? read_picture(picture) : std::nullopt;
}

void use_fonts_in_folder() {
    if (!state.lettering)
        return;
    state.lettering->fonts = load_fonts(state.fonts_folder, state.lettering->menu_page.palette);
    lettering_set_options(state.options);
}
} // namespace

void lettering_start(const std::filesystem::path &fonts_folder) { state.fonts_folder = fonts_folder; }

std::optional<std::string> lettering_restore_fonts() {
    auto problem = restore_fonts(state.fonts_folder);
    if (!problem)
        use_fonts_in_folder();
    return problem;
}

std::optional<std::string> lettering_rebuild_fonts() {
    if (japanese_game()) // whose pictures have none of these letters
        return "choose English and restart first";
    const Lettering *own = lettering();
    const auto letters = own ? cut_disc_fonts(read_text_picture, own->menu_page) : std::nullopt;
    if (!letters)
        return "the letters are not where they are on the US disc";
    auto problem = write_disc_fonts(state.fonts_folder, *letters, own->menu_page.palette);
    if (!problem)
        use_fonts_in_folder();
    return problem;
}

std::string lettering_import_workbook() {
    std::string came = use_workbook();
    lettering_set_options(state.options);
    return came;
}

void lettering_forget_workbook() {
    state.retranslation.emplace();
    lettering_set_options(state.options);
}

void lettering_set_options(const TextOptions &options) {
    state.options = options;
    if (!state.pages_uploaded)
        return;
    if (const Lettering *own = modern())
        upload_modern_pages(*own);
    else if (lettering())
        upload_disc_pages(*lettering());
}
} // namespace kf

extern "C" void kf_hook_text_pages_uploaded(void) {
    kf::state.pages_uploaded = true;
    if (kf::Lettering *own = kf::lettering(); own && own->japanese)
        own->japanese->forget();
    if (const kf::Lettering *own = kf::modern())
        kf::upload_modern_pages(*own);
}

extern "C" int kf_hook_menu_label(const struct KfMenuLabel *label, struct KfMenuLetter *letters) {
    using namespace kf;
    const PlacedLabel placed = placed_label(*label);
    Lettering *own = japanese_game() ? lettering() : nullptr;
    auto drawn = own ? japanese_letters_of(*own, placed) : std::nullopt;
    if (!drawn)
        drawn = english_letters_of(placed, label->spaces);
    if (!drawn)
        return -1;
    const std::size_t count = std::min(drawn->size(), std::size_t{KF_MENU_LETTERS});
    std::copy_n(drawn->begin(), count, letters);
    return static_cast<int>(count);
}

extern "C" void kf_hook_message_box(const struct KfMenuLabel *first, struct KfMessageBox *box) {
    using namespace kf;
    const JapaneseGame *game = japanese_game();
    if (!game || !game->script)
        return;
    const Lettering *own = lettering();
    if (!own || !own->japanese)
        return;
    if (const auto other = game->script->message_box(placed_label(*first)))
        *box = {other->x, other->y, other->width, other->height};
}

extern "C" int kf_hook_menu_shadow(void) { return kf::state.options.shadow_menus && kf::modern() ? 1 : 0; }

extern "C" int kf_hook_picture_shadow(void) { return kf::state.options.shadow_pictures && kf::modern() ? 1 : 0; }

extern "C" void kf_hook_message_picture(int archive, int entry, void *tim) {
    using namespace kf;
    const Lettering *own = modern();
    if (!own)
        return;
    // A message picture's whole size: two headers, a palette and the pixels.
    constexpr std::size_t pixel_bytes = static_cast<std::size_t>(picture_size) * picture_size / 2;
    constexpr std::size_t picture_bytes = 64 + pixel_bytes;
    const std::span bytes(static_cast<u8 *>(tim), picture_bytes);
    const auto layout = tim_layout(bytes);
    if (!layout || layout->width != picture_size || layout->height != picture_size)
        return;
    const std::span<u8> packed = bytes.subspan(layout->pixels_at, pixel_bytes);
    const IndexedImage picture{picture_size, picture_size, unpack_pixels(packed),
                               read_palette(bytes.subspan(layout->palette_at))};
    const auto words = words_of_picture(archive, entry, picture);
    if (!words)
        return;
    const PictureStyle style = picture_style(archive, entry);
    const Font &font = style == PictureStyle::card ? own->fonts.sign : own->fonts.dialogue;
    pack_pixels(letter_picture(picture, *words,
                               {font, style, spacing_of(state.options.proportional_pictures)}),
                packed);
}
