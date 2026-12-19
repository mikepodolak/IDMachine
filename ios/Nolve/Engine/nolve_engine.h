/* Nolve's engine, as Swift sees it.
 *
 * Build step 1: SCAPE's real engine (scape/, core/, fm1-base's host build) runs inside the app. Everything here is
 * safe to call from the main thread: commands are queued and carried out on the audio thread at the next block, and
 * the state reads are plain snapshots (a value may be one block old). Only nv_render runs on the audio thread.
 *
 * PULSE joins in a later step: both engines are built from the same fm1-base host, so they need their symbols kept
 * apart before they can share one binary. */
#ifndef NOLVE_ENGINE_H
#define NOLVE_ENGINE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- lifetime (main thread) --- */
void nv_boot(const uint8_t *saved, uint32_t saved_len);   /* saved: the last session's store (NULL: a fresh one) */
const uint8_t *nv_saved(uint32_t *len);                   /* the store to keep: write it to a file on the way out */
int nv_saved_dirty(void);                                 /* 1: something changed since the last nv_saved */

/* --- the audio thread: n frames at 44.1 kHz into two channels, -1..1 --- */
void nv_render(float *left, float *right, uint32_t n);

/* --- commands (any thread; carried out on the audio thread) --- */
void nv_play(int on);                     /* 1 start from the top, 0 stop */
void nv_load_demo(int n);                 /* 0 INIT, 1.. the demos (nv_demo_count) */
void nv_note(int degree, int on);         /* audition: a scale degree on the selected track (0 = the key's root) */
void nv_select_track(int t);              /* 0..7 */

/* --- state (any thread; snapshots) --- */
typedef struct {
    int32_t playing;                      /* 1 while the transport runs */
    int32_t bpm;
    int32_t key;                          /* 0 C .. 11 B */
    int32_t scale;                        /* index into nv_scale_name */
    int32_t bar, beat, sixteenth;         /* the position: bar from 1, beat 1..4, sixteenth 1..4 */
    int32_t scene;                        /* the demo last loaded (0 INIT) */
    int32_t track;                        /* the selected track */
    int32_t cpu;                          /* the engine's share of real time, % */
} nv_state_t;
void nv_state(nv_state_t *out);

int nv_demo_count(void);
const char *nv_demo_name(int n);
const char *nv_scale_name(int s);
const char *nv_track_name(int t);         /* the track's role: BASS .. PAD */

#ifdef __cplusplus
}
#endif
#endif
