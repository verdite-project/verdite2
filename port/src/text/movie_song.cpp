// The Japanese movies' songs, through the console's sound library as the
// Japanese programs play them.
#include <kf/psx/sdk.h>
#include <kf/text/japanese_disc.h>
#include <kf/text/movie_hooks.h>
#include <kf/text/song_file.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {
struct MovieSong {
    std::vector<unsigned int> sequence; // the library reads it while it plays
    short bank = -1;
    short id = -1;
};
MovieSong song;

void close_song() {
    if (song.id >= 0) {
        SsSeqStop(song.id);
        SsSeqClose(song.id);
    }
    if (song.bank >= 0)
        SsVabClose(song.bank);
    song = {};
}

bool open_song(std::vector<kf::u8> file, int number) {
    const auto layout = kf::text::song_layout(file, number);
    if (!layout)
        return false;
    song.bank = SsVabOpenHead(file.data() + layout->bank_at, -1);
    if (song.bank < 0 || SsVabTransBody(file.data() + layout->samples_at, song.bank) != song.bank)
        return false;
    // The library looks this far for the sequence's end, so a broken one finds zeros.
    constexpr std::size_t longest_words = 0x40000 / sizeof(unsigned int);
    const std::size_t bytes = std::min(file.size() - layout->sequence_at, longest_words * sizeof(unsigned int));
    song.sequence.assign(longest_words, 0);
    std::memcpy(song.sequence.data(), file.data() + layout->sequence_at, bytes);
    song.id = SsSeqOpen(song.sequence.data(), song.bank);
    return song.id >= 0;
}

void play(short times) { // 0 repeats
    SsSeqSetVol(song.id, KF_MOVIE_SONG_VOLUME, KF_MOVIE_SONG_VOLUME);
    SsSeqPlay(song.id, SSPLAY_PLAY, times);
}
} // namespace

extern "C" int kf_hook_japanese_movies(void) { return kf::japanese_game() ? 1 : 0; }

extern "C" void kf_hook_movie_song_start(enum KfMovieSong which) {
    const kf::JapaneseGame *game = kf::japanese_game();
    if (!game)
        return;
    close_song();
    const bool is_opening = which == KF_OPENING_SONG;
    // OP.D's first is the title's.
    if (!open_song(is_opening ? game->opening_songs : game->ending_song, is_opening ? 1 : 0)) {
        std::fprintf(stderr, "kf2: japanese: the %s's song cannot be read\n", is_opening ? "opening" : "ending");
        close_song();
        return;
    }
    play(is_opening ? 1 : 0);
}

extern "C" void kf_hook_movie_song_volume(int volume) {
    if (song.id >= 0)
        SsSeqSetVol(song.id, static_cast<short>(volume), static_cast<short>(volume));
}

extern "C" void kf_hook_movie_song_play_once(void) {
    if (song.id < 0)
        return;
    SsSeqStop(song.id);
    play(1);
}

extern "C" void kf_hook_movie_song_end(void) { close_song(); }
