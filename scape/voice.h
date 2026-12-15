/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine SCAPE: a voice, shared by the app (scape_app.c, the unity build: notes on, notes off, what each block
 * asks) and the voice renderer (dsp/voice.c: its own unit, at -O2, in RAM, out of the way of the flash's cache misses;
 * either core runs it). */
#pragma once
#include <stdint.h>

#define SV_MAX 256u                      /* samples a block at the most (APP_BLOCK) */
enum { E_FM, E_VA, E_WT, NENGINE };
enum { W_BEND, W_SYNC, W_MIRROR, W_FOLD, NWARP };
#define WT_N 256
#define WT_FRAMES 8

typedef struct {
    float f, ft, kg;                     /* cycles a sample; gliding to ft by kg */
    float p1, p2, prev;                  /* phases (turns); FM: carrier, modulator; VA, WT: two oscillators */
    float ratio, index, ienv, ki, fb;    /* FM; ienv: the envelope that falls (FM's index, VA's filter, WT's MOVE) */
    float y1, y2, y3, y4, cut, res, envamt, wave, det;   /* VA, WT: the ladder; its cutoff and envelope */
    float wpos, wmove, wamt, drive;      /* WT: the table's position, MOVE's reach, the warp; DRIVE */
    float fa1, fa2, fa3, ic1, ic2;       /* FM: its low-pass (a state-variable filter) */
    float hpx, hpy;                      /* a DC blocker (a warp, a drive, a feedback can lean the wave off centre) */
    float amp, sus, ka, kd, kr, gain, pl, pr;            /* the envelope; the voice's level and pan */
    float last, dc;                      /* its last output; a stolen voice's, fading (no click) */
    float held;                          /* CRUSH: the held sample */
    uint32_t age, off;                   /* off: the sample it lets go (SV_HELD: a key holds it) */
    uint16_t start;                      /* this block: where it starts (a note on mid-block) */
    uint8_t on, stage, trk, key, engine, hold, holdc, qbits;   /* stage 0 attack, 1 decay, 2 release */
    uint8_t table, wtype;
} voice_t;
#define SV_HELD 0xFFFFFFFFu

/* what a block asks of a voice, worked out by the app */
typedef struct {
    float *ol, *or_, *fd, *fr;           /* where it goes: left, right, the delay's send, the reverb's */
    float sd, sr;                        /* its sends */
    float pm;                            /* its pitch (the LFO), a multiplier */
    float timbre;                        /* the LFO's TIMBRE, 1 at rest */
    float gcut;                          /* VA, WT: the ladder's coefficient this block */
    const int16_t *wt;                   /* WT: its table, [WT_FRAMES][2][WT_N] */
    float *tmp;                          /* scratch, the block's length (one a core) */
    uint32_t n, rel;                     /* the block's samples; where it lets go (n: not this block) */
} sv_ctx_t;

void sv_render(voice_t *v, const sv_ctx_t *c);   /* (in RAM: from the flash, call it through PLAT_FAR) */
