#ifndef KF_PLATFORM_FLASH_RECORDER_H
#define KF_PLATFORM_FLASH_RECORDER_H

// The flash recorder, Holyland's: the last two seconds of pictures shown are
// always kept on the GPU, and F8 writes them out, so something seen for one
// picture can be looked at after it has gone. Each press makes a folder in the
// user folder's captures/:
//
//     flash_<picture>_<date>-<time>/
//         0000.png ...   the whole window, oldest first, at most 540 rows high
//         pictures.txt   which picture of the run each is, the update it shows and when
//         slot0.state    a save state of the moment after (the game's update had to end first)
//
// scripts/flash_find.py finds the odd pictures in one. Nothing is recorded while
// the pictures are read back, a few seconds. KF_FLASH_RECORDER=0 turns it off and keeps nothing.
//
// Game thread; the files are written on a thread of its own.

#include <verdite/agent.h>

#include <cstdint>
#include <string>
#include <vector>

namespace kf {
void flash_recorder_start(const std::string &user_folder); // once the renderer has started
void flash_recorder_stop(); // before the renderer stops; finishes the picture being written

// F8: a notice says what it does, or why it cannot.
void flash_recorder_key();

// ---- the host's side
struct ShownPicture {
    std::uint64_t number;  // of the pictures shown since the start
    std::uint64_t shown_ns; // host clock
    std::uint64_t update;  // pictures the game has given so far
    std::uint64_t update_ns; // when it gave the last
};
void flash_recorder_shown(const ShownPicture &picture);
// How many pictures a second to make room for; 0: as many as turn out to be shown.
void flash_recorder_set_rate(int pictures_per_second);
void flash_recorder_poll(); // each host poll: hands the writer its pictures

std::vector<verdite::AgentCommand> flash_recorder_commands();
} // namespace kf

#endif // KF_PLATFORM_FLASH_RECORDER_H
