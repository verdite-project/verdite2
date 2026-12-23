#include <kf/platform/cursor_memory.h>
#include <kf/platform/game_hooks.h>

#include <algorithm>
#include <array>
#include <cstddef>

namespace kf {
namespace {
CursorMemoryOptions options;
std::array<std::optional<Remembered>, static_cast<std::size_t>(MenuPage::count)> remembered;

std::optional<MenuPage> page_from(int page) {
    if (page < 0 || page >= static_cast<int>(MenuPage::count))
        return std::nullopt;
    return static_cast<MenuPage>(page);
}
bool remembers(MenuPage page) {
    return options.enabled && (page == MenuPage::items ? options.items : options.magic);
}
} // namespace

void cursor_memory_set_options(const CursorMemoryOptions &changed) {
    options = changed;
    if (!options.enabled) // on, it keeps what it remembers through a change of another setting
        remembered = {};
}

ListCursor cursor_place(std::span<const u8> ids, u8 visible_rows, std::optional<Remembered> memory) {
    if (ids.empty() || !memory || visible_rows == 0)
        return {0, 0, 0};
    const auto at = std::find(ids.begin(), ids.end(), memory->id);
    const std::size_t selected =
        at != ids.end() ? static_cast<std::size_t>(at - ids.begin()) : std::min<std::size_t>(memory->row, ids.size() - 1);
    const std::size_t cursor_row = std::min<std::size_t>(selected, visible_rows - 1u);
    return {static_cast<u8>(selected), static_cast<u8>(selected - cursor_row), static_cast<u8>(cursor_row)};
}
} // namespace kf

extern "C" void kf_hook_menu_cursor_place(int page, const unsigned char *ids, int count,
                                          KfMenuCursor *cursor) {
    const auto which = kf::page_from(page);
    if (!which || !kf::remembers(*which) || !ids || !cursor || count <= 0 || count > 255)
        return;
    const kf::ListCursor placed = kf::cursor_place({ids, static_cast<std::size_t>(count)}, cursor->visible_rows,
                                                   kf::remembered[static_cast<std::size_t>(*which)]);
    cursor->selected_index = placed.selected;
    cursor->scroll_offset = placed.scroll;
    cursor->cursor_row = placed.cursor_row;
}

extern "C" void kf_hook_menu_cursor_place_on(int id, const unsigned char *ids, int count, KfMenuCursor *cursor) {
    if (!kf::options.enabled || !kf::options.equipped || !ids || !cursor || count <= 0 || count > 255 || id < 0 || id > 255)
        return;
    const std::span<const kf::u8> list{ids, static_cast<std::size_t>(count)};
    if (std::find(list.begin(), list.end(), static_cast<kf::u8>(id)) == list.end())
        return;
    const kf::ListCursor placed =
        kf::cursor_place(list, cursor->visible_rows, kf::Remembered{static_cast<kf::u8>(id), 0});
    cursor->selected_index = placed.selected;
    cursor->scroll_offset = placed.scroll;
    cursor->cursor_row = placed.cursor_row;
}

extern "C" void kf_hook_menu_cursor_record(int page, int id, int row) {
    const auto which = kf::page_from(page);
    if (!which || !kf::remembers(*which) || id < 0 || id > 255 || row < 0 || row > 255)
        return;
    kf::remembered[static_cast<std::size_t>(*which)] = kf::Remembered{static_cast<kf::u8>(id), static_cast<kf::u8>(row)};
}
