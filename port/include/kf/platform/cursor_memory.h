#ifndef KF_PLATFORM_CURSOR_MEMORY_H
#define KF_PLATFORM_CURSOR_MEMORY_H

// Cursor memory (King's Field III style): the in-game menu's Items and Magic
// pages open on what was last highlighted, and the Equipment sub menus (gear
// and the Cast button's spell) on what is equipped, where the game opens them
// on the first entry. Remembered by id (the item or spell), so it stays on the same
// thing when the list changes; when that id is gone, on the same row number,
// which is the next entry. Verdite2's CursorMemory, on the decomp; the game
// calls the hooks (game_hooks.h) where a page builds its list and after each
// step of it. Game thread.

#include <kf/platform/types.h>

#include <optional>
#include <span>

namespace kf {
struct CursorMemoryOptions {
    bool enabled = false; // gameplay.cursor_memory; the others are parts of it
    bool items = true;    // gameplay.cursor_items
    bool magic = true;    // gameplay.cursor_magic
    bool equipped = true; // gameplay.cursor_equipped: the Equipment sub menus
};
void cursor_memory_set_options(const CursorMemoryOptions &options);

enum class MenuPage : u8 { items, magic, count };

struct Remembered {
    u8 id;
    u8 row; // the entry's index when it was highlighted
};

// Where a list of ids opens: its highlighted entry, and the window's top
// entry for that many visible rows (the cursor as low as it can go, as the
// list's own wrap to the end leaves it).
struct ListCursor {
    u8 selected;
    u8 scroll;
    u8 cursor_row;
};
ListCursor cursor_place(std::span<const u8> ids, u8 visible_rows, std::optional<Remembered> remembered);
}

#endif // KF_PLATFORM_CURSOR_MEMORY_H
