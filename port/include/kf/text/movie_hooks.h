#ifndef KF_TEXT_MOVIE_HOOKS_H
#define KF_TEXT_MOVIE_HOOKS_H

/* What the title and movie programs ask the port of a Japanese run, in plain C
   (kf/text/japanese_disc.h). The movies themselves come from the disc's sectors. */

#ifdef __cplusplus
extern "C" {
#endif

/* Whether this run has the Japanese title, movies and music. */
int kf_hook_japanese_movies(void);

/* The volume the Japanese programs play a movie's song at. */
enum { KF_MOVIE_SONG_VOLUME = 0x40 };

/* A silent Japanese movie's song: the opening's once, the ending's over and
   over. One plays at a time. */
enum KfMovieSong { KF_OPENING_SONG, KF_ENDING_SONG };
void kf_hook_movie_song_start(enum KfMovieSong which);
void kf_hook_movie_song_volume(int volume);
void kf_hook_movie_song_play_once(void); /* from its start, at its volume */
void kf_hook_movie_song_end(void);

#ifdef __cplusplus
}
#endif

#endif /* KF_TEXT_MOVIE_HOOKS_H */
