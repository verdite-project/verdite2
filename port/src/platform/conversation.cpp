#include <kf/platform/conversation.h>
#include <kf/platform/game_hooks.h>

namespace kf {
namespace {
ConversationOptions options;
LineClose last_close = LineClose::other;
} // namespace

void conversation_set_options(const ConversationOptions &changed) { options = changed; }

LineClose line_close_from(u32 buttons, u32 interact_mask, u32 cancel_mask) {
    if ((buttons & cancel_mask) != 0)
        return LineClose::cancel;
    if ((buttons & interact_mask) != 0)
        return LineClose::interact;
    return LineClose::other;
}
} // namespace kf

extern "C" void kf_hook_talk_begin(void) { kf::last_close = kf::LineClose::other; }

extern "C" void kf_hook_talk_line_closed(unsigned int buttons, unsigned int interact_mask,
                                         unsigned int cancel_mask) {
    kf::last_close = kf::line_close_from(static_cast<kf::u32>(buttons), static_cast<kf::u32>(interact_mask),
                                         static_cast<kf::u32>(cancel_mask));
}

extern "C" int kf_hook_talk_next_line(void) {
    if (!kf::options.enabled || kf::last_close != kf::LineClose::interact)
        return 0;
    kf::last_close = kf::LineClose::other; // the next line has to close with Interact again
    return 1;
}

extern "C" int kf_hook_talk_ended_by_cancel(void) {
    return kf::options.enabled && kf::options.guard_menu && kf::last_close == kf::LineClose::cancel ? 1 : 0;
}

extern "C" int kf_hook_talk_keeps_pose(void) { return kf::options.keep_pose ? 1 : 0; }

// Game thread: menu_fade_transition.
extern "C" int kf_hook_message_fade_vblanks(void) { return kf::options.fade_vblanks; }
