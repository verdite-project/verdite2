#include <kf/psx/sdk.h>
#include <kf/text/font_files.h>
#include <kf/text/hud_text.h>
#include <kf/text/letter_case.h>
#include <kf/text/lettering.h>
#include <kf/text/menu_text.h>
#include <kf/text/picture_reader.h>
#include <kf/text/retranslation.h>
#include <kf/text/text_hooks.h>

#include "../runtime/runtime.h"

#include <algorithm>
#include <cstdio>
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
};

struct State {
    std::filesystem::path fonts_folder;
    TextOptions options;
    bool looked = false; // for the disc's pages, found or not
    std::optional<Lettering> lettering;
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

// FDAT.T's entry with the text pages.
std::vector<u8> read_shared_pages() {
    u32 lba = 0, size = 0;
    if (!psx::disc_find("CD\\COM\\FDAT.T;1", &lba, &size))
        return {};
    const std::vector<u8> table = read_sectors(lba, 1);
    const auto span = archive_extent(table, shared_pages_entry);
    if (!span || (span->first + span->count) * disc_sector_bytes > size)
        return {};
    return read_sectors(lba + static_cast<u32>(span->first), span->count);
}

const Lettering *lettering() {
    if (state.looked)
        return state.lettering ? &*state.lettering : nullptr;
    state.looked = true;
    const std::vector<u8> pages = read_shared_pages();
    auto menu_page = video_block(pages, menu_page_x, menu_page_y);
    auto hud_page = video_block(pages, hud_page_x, hud_page_y);
    if (!menu_page || !hud_page) {
        std::fprintf(stderr, "kf2: text: the disc's font was not found; its own lettering is used\n");
        return nullptr;
    }
    Fonts fonts = load_fonts(state.fonts_folder, menu_page->palette);
    auto messages = read_hud_page(*hud_page);
    state.lettering.emplace(
        Lettering{*std::move(menu_page), *std::move(hud_page), std::move(messages), std::move(fonts)});
    return &*state.lettering;
}

// The lettering while the text is in the modern font.
const Lettering *modern() { return modern_lettering(state.options) ? lettering() : nullptr; }

bool retranslated(bool part) { return state.options.language == TextLanguage::retranslation && part; }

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
        std::ranges::copy(retranslated_hud_messages(), messages.begin());
        return messages;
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
    const auto words = retranslated_label(std::u16string_view(label).substr(start, length),
                                          spaces == LabelSpaces::align_right ? LabelPlace::window
                                                                             : LabelPlace::elsewhere);
    if (!words)
        return std::nullopt;
    const std::size_t indent =
        spaces == LabelSpaces::condition ? condition_cells - std::min(words->size(), condition_cells) : start;
    return std::u16string(indent, u' ').append(*words);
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

// The words to letter a picture again with; nothing to show it as it is.
std::optional<std::u16string> words_of_picture(int archive, int entry, const IndexedImage &picture) {
    if (retranslated(state.options.retranslated_pictures))
        if (const PictureWords *words = picture_words(retranslated_pictures(), archive, entry))
            return std::u16string(words->words);
    return state.options.pictures ? read_picture(picture) : std::nullopt;
}
} // namespace

void lettering_start(const std::filesystem::path &fonts_folder) { state.fonts_folder = fonts_folder; }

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
    if (const kf::Lettering *own = kf::modern())
        kf::upload_modern_pages(*own);
}

extern "C" int kf_hook_menu_label(const unsigned char *codes, enum KfLabelSpaces spaces, KfMenuLetter *letters) {
    using namespace kf;
    const Lettering *own = modern();
    if (!own)
        return -1;
    const unsigned char *end = std::find(codes, codes + menu_label_cells, 0xFF);
    const auto label = label_text({codes, end});
    if (!label)
        return -1;
    static_assert(KF_MENU_LETTERS == menu_label_cells);
    int count = 0;
    for (const MenuLetter &letter : letters_of(*own, *label, spaces))
        if (count < KF_MENU_LETTERS)
            letters[count++] = letter_of(letter);
    return count;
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
