#ifndef KF_PLATFORM_CONVERSATION_H
#define KF_PLATFORM_CONVERSATION_H

// King's Field III style conversations: while an NPC's line is up, Interact
// goes straight to their next line and Cancel ends the conversation; at the end
// of their dialogue Interact repeats the last line until Cancel. NPCs that open
// a menu after talking (shops, the fortune teller) are left as they are.
// Verdite2's NpcDialogue, on the decomp: GAME's talk routine
// (event_target_stream_execute) shows one line a call and keeps its place, so
// the next line is the script run again; the hooks are in game_hooks.h.
// Game thread.

#include <kf/platform/types.h>

namespace kf {
struct ConversationOptions {
    bool enabled = false; // gameplay.npc_dialogue, off as in Verdite2
    bool keep_pose = true;  // gameplay.dialogue_keep_pose: no animations between the lines of one conversation
    bool guard_menu = true; // gameplay.dialogue_guard_menu: ending one with Cancel does not open the menu
    int fade_vblanks = 1; // gameplay.message_fade, 1 to 4: how long each step of a message's fade is shown
};
void conversation_set_options(const ConversationOptions &options);

// Which button closed a line: Cancel wins over Interact when both are down.
enum class LineClose : u8 { other, interact, cancel };
LineClose line_close_from(u32 buttons, u32 interact_mask, u32 cancel_mask);
}

#endif // KF_PLATFORM_CONVERSATION_H
