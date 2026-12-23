#ifndef KF_TEXT_JAPANESE_PROGRAM_H
#define KF_TEXT_JAPANESE_PROGRAM_H

// Where the menus' labels are in the US and Japanese GAME.EXE: main's tables,
// measured there (its patches/japanese/JapaneseMenuText.cs, JapaneseProgram.cs and
// docs/JAPANESE.md). Addresses and counts only. A Japanese address is the
// PlayStation the Best program's; moved_in_1995 has the first release's.

#include <kf/platform/types.h>

#include <array>
#include <cstdint>

namespace kf::text {
// FNV-1a of the whole files.
inline constexpr std::uint64_t us_program_hash = 0x826a9d162341b295, best_program_hash = 0xa739f659d0f9c665,
                               first_program_hash = 0x8dc35ee4030b0919;

// Tables of labels: each program's first text, the bytes from one to the next, and how many.
struct LabelTable {
    u32 us, japanese;
    u32 us_stride, japanese_stride;
    u32 count;
};
inline constexpr u32 record_bytes = 0x1C, record_text_at = 4; // a placed label: x, y, text
inline constexpr LabelTable option_groups = {0x80064CD4, 0x80064C6C, record_bytes, record_bytes, 7 * 11};
// Items and spells; then equipment slots, the status page's words and conditions.
inline constexpr LabelTable names = {0x80065B24, 0x8006592C, 24, 24, 140};
inline constexpr LabelTable status_words = {0x80065674, 0x8006560C, 24, 20, 24};

// A US call that draws a label its routine builds, and the Japanese calls, in
// one routine, that draw the same words (0 for none).
struct LabelCall {
    u32 us, japanese_routine;
    std::array<u32, 3> japanese;
};
// clang-format off
inline constexpr std::array<LabelCall, 29> label_calls = {{
    {0x8001CCE8, 0x8001C3D8, {0x8001C758, 0x8001C764, 0x8001C770}}, {0x8001CCF8, 0x8001C3D8, {0x8001C77C, 0x8001C788}},
    {0x8001F2D0, 0x8001EB20, {0x8001EB84}}, {0x8001F3A0, 0x8001EB20, {0x8001EC10}},
    {0x8001F40C, 0x8001EB20, {0x8001EC74}}, {0x8001F4D4, 0x8001EB20, {0x8001ED2C}},
    {0x8001F5D4, 0x8001EB20, {0x8001EDEC}}, {0x8001F640, 0x8001EB20, {0x8001EE48}},
    {0x8001F708, 0x8001EB20, {0x8001EEC8}}, {0x8001FAB4, 0x8001EB20, {0x8001F11C}},
    {0x8001FBF8, 0x8001F1B4, {0x8001F224}}, {0x8001FC44, 0x8001F1B4, {0x8001F25C}},
    {0x8001FCCC, 0x8001F1B4, {0x8001F2CC}}, {0x8001FD38, 0x8001F1B4, {0x8001F324}},
    {0x8001FDD0, 0x8001F1B4, {0x8001F390}}, {0x8001FE58, 0x8001F1B4, {0x8001F3E0}},
    {0x8001FEE8, 0x8001F1B4, {0x8001F430}}, {0x8001FF70, 0x8001F1B4, {0x8001F480}},
    {0x80020000, 0x8001F1B4, {0x8001F4D0}}, {0x800200BC, 0x8001F1B4, {0x8001F544}},
    {0x800200FC, 0x8001F1B4, {0x8001F578}}, {0x80020178, 0x8001F1B4, {0x8001F5D4}},
    {0x800201E4, 0x8001F1B4, {0x8001F628}}, {0x8002025C, 0x8001F1B4, {0x8001F67C}},
    {0x800202E4, 0x8001F1B4, {0x8001F6E0}}, {0x8002036C, 0x8001F1B4, {0x8001F730}},
    {0x800203FC, 0x8001F1B4, {0x8001F780}}, {0x80020484, 0x8001F1B4, {0x8001F7D0}},
    {0x80020514, 0x8001F1B4, {0x8001F820}},
}};
// clang-format on

// The shop's heading, whose words are chosen by its routine's first argument.
struct ChosenLabelCall {
    u32 us_routine, us, japanese_routine, japanese;
};
inline constexpr std::array<ChosenLabelCall, 2> chosen_label_calls = {{
    {0x800216C0, 0x8002176C, 0x80020A00, 0x80020A9C},
    {0x800216C0, 0x80021854, 0x80020A00, 0x80020B50},
}};
inline constexpr std::array<u32, 2> label_choices = {0, 3};

// A call that asks one of two things, whose labels are its two arguments.
struct QuestionCall {
    u32 us, japanese_routine, japanese;
};
inline constexpr std::array<QuestionCall, 4> question_calls = {{
    // ON / OFF, QUIT / RETURN, YES / NO in the format question, YES / NO in the shops
    {0x8001BDD4, 0x8001B574, 0x8001B758},
    {0x8001BB34, 0x8001B3EC, 0x8001B528},
    {0x8001CC9C, 0x8001C3D8, 0x8001C730},
    {0x8002088C, 0x8001F9E0, 0x8001FC64},
}};

// The routines that write a memory card message's labels, and the first Japanese
// call of each with the routine it is in: the message's box is the next one opened there.
struct MessageBuilder {
    u32 us, japanese, caller, call;
};
inline constexpr std::array<MessageBuilder, 9> message_builders = {{
    {0x8001CD60, 0x8001C804, 0x8001B7E8, 0x8001B82C},
    {0x8001C3BC, 0x8001BD28, 0x8001B7E8, 0x8001B890},
    {0x8001C4B4, 0x8001BE3C, 0x8001B7E8, 0x8001B90C},
    {0x8001D148, 0x8001CD88, 0x8001BAC8, 0x8001BC54},
    {0x8001D1C8, 0x8001CDF8, 0x8001BAC8, 0x8001BCA8},
    {0x8001CDE0, 0x8001C8E0, 0x8001C210, 0x8001C240},
    {0x8001CED8, 0x8001CA24, 0x8001C210, 0x8001C2B4},
    {0x8001D0C8, 0x8001CCA8, 0x8001C210, 0x8001C308},
    {0x8001CFD0, 0x8001CB64, 0x8001C210, 0x8001C36C},
}};
// The two routines that open the box: the labels are the second or the first argument.
inline constexpr u32 box_after_title = 0x8001B2CC, box_alone = 0x8001D064;
// The format question opens its own.
inline constexpr u32 format_routine = 0x8001C3D8, format_box_call = 0x8001C7A8, us_format_label_call = 0x8001CCE8;

struct MovedAddress {
    u32 best, first;
};
// clang-format off
inline constexpr std::array<MovedAddress, 79> moved_in_1995 = {{
    {0x8001B2CC, 0x8001B030}, {0x8001B3EC, 0x8001B14C}, {0x8001B528, 0x8001B294}, {0x8001B574, 0x8001B2DC},
    {0x8001B758, 0x8001B4C8}, {0x8001B7E8, 0x8001B554}, {0x8001B82C, 0x8001B598}, {0x8001B890, 0x8001B5FC},
    {0x8001B90C, 0x8001B678}, {0x8001BAC8, 0x8001B834}, {0x8001BC54, 0x8001B9B8}, {0x8001BCA8, 0x8001BA0C},
    {0x8001BD28, 0x8001BA80}, {0x8001BE3C, 0x8001BB94}, {0x8001BFA4, 0x8001BCFC}, {0x8001BFD4, 0x8001BD2C},
    {0x8001C210, 0x8001BF68}, {0x8001C240, 0x8001BF98}, {0x8001C2B4, 0x8001C00C}, {0x8001C308, 0x8001C060},
    {0x8001C35C, 0x8001C0B4}, {0x8001C36C, 0x8001C0C4}, {0x8001C3D8, 0x8001C12C}, {0x8001C730, 0x8001C45C},
    {0x8001C758, 0x8001C4A8}, {0x8001C764, 0x8001C4B8}, {0x8001C770, 0x8001C4C8}, {0x8001C77C, 0x8001C4D8},
    {0x8001C788, 0x8001C4E8}, {0x8001C7A8, 0x8001C508}, {0x8001C804, 0x8001C550}, {0x8001C8E0, 0x8001C62C},
    {0x8001CA24, 0x8001C770}, {0x8001CB64, 0x8001C8B0}, {0x8001CCA8, 0x8001C9F4}, {0x8001CD88, 0x8001CAD4},
    {0x8001CDF8, 0x8001CB44}, {0x8001D064, 0x8001CDB0}, {0x8001EB20, 0x8001E94C}, {0x8001EB84, 0x8001E9A4},
    {0x8001EC10, 0x8001EA34}, {0x8001EC74, 0x8001EAA0}, {0x8001ED2C, 0x8001EB68}, {0x8001EDEC, 0x8001EC38},
    {0x8001EE48, 0x8001EC9C}, {0x8001EEC8, 0x8001ED24}, {0x8001F11C, 0x8001EF78}, {0x8001F1B4, 0x8001F008},
    {0x8001F224, 0x8001F074}, {0x8001F25C, 0x8001F0B0}, {0x8001F2CC, 0x8001F124}, {0x8001F324, 0x8001F184},
    {0x8001F390, 0x8001F1F8}, {0x8001F3E0, 0x8001F250}, {0x8001F430, 0x8001F2A8}, {0x8001F480, 0x8001F300},
    {0x8001F4D0, 0x8001F358}, {0x8001F544, 0x8001F3D4}, {0x8001F578, 0x8001F408}, {0x8001F5D4, 0x8001F46C},
    {0x8001F628, 0x8001F4C4}, {0x8001F67C, 0x8001F520}, {0x8001F6E0, 0x8001F58C}, {0x8001F730, 0x8001F5E4},
    {0x8001F780, 0x8001F63C}, {0x8001F7D0, 0x8001F694}, {0x8001F820, 0x8001F6EC}, {0x8001F8CC, 0x8001F798},
    {0x8001F9E0, 0x8001F8B8}, {0x8001FC64, 0x8001FB40}, {0x800207C8, 0x80020748}, {0x80020A00, 0x80020990},
    {0x80020A9C, 0x80020A28}, {0x80020B50, 0x80020AF0}, {0x8002108C, 0x800210AC}, {0x8002173C, 0x800217F0},
    {0x80064C6C, 0x80063F70}, {0x8006560C, 0x80064910}, {0x8006592C, 0x80064C30},
}};
// clang-format on
} // namespace kf::text

#endif // KF_TEXT_JAPANESE_PROGRAM_H
