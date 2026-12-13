/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine PULSE: an orbit sequencer for percussion. Part of fm1-base's unity build (pulse/app.c includes it).
 *
 * Eight tracks, each a ring. Every ring turns once a bar (or at its own ratio of that) past a gate at the bottom of the
 * map; a hit fires the moment it crosses the gate. A ring has STEPS (1..16) spaced around it, any of them hits; WARP
 * bunches or spreads the spacing (the same hits, other timings); SNAP keeps them on the 32nd grid.
 *
 * A track plays a sound from the bank (core/bank.c: 64 sounds in eight families). Track colour is the track's
 * (TRACK_COLOUR); the sound's family gives the form. The encoders mean the same everywhere:
 *   SELECT the page   ALGO the track   PRESET the track's sound (SEL held: a whole family)   K1..K4 the page.
 *   HOME  ORBITS  the map; K: DENSITY GROOVE MUTATE FILTER (the whole song)   keys play the track
 *         CLOCK   K: TEMPO SWING TUNE VOLUME
 *         MIXER   K: four tracks' levels; white keys mute, SEL held + white key solos
 *         CHANCE  K: DEPTH WHAT WHO DRIFT; a key rolls, SEL undoes
 *   SEQ   PATTERN K: STEPS FILL ROTATE WARP; the white keys are the track's steps; hold one and turn PRESET:
 *                 that step plays another sound (a lock), back to the track's own sound clears it
 *         MOTION  K: SPEED AUTO-ROTATE CHANCE SNAP
 *   EDIT  SOUND   K: the sound's four knobs; SEL solos the track
 *         SONG    the 16 patterns and the chain; K: CURSOR PATTERN REPEATS LENGTH; a key writes that pattern into
 *                 the chain (SEL held: inserts it); SEL + K4: a copy of the entry in (right), the entry out (left);
 *                 SEL turns song mode on (PLAY runs the chain, from the cursor while this page shows)
 *   HOME held + a white key: that pattern (A1 .. D4) next, at the bar's end; with SEL held too: the pattern copied there
 *   PLAY the clock, SAVE keeps everything. */
#include <stddef.h>
#include "fastmath.h"
#include "ui.c"
#include "bank.c"
#include "fxbus.c"
#include "demo_song.h"
#ifdef PLAT_HOST
#include <stdio.h>
#include <stdlib.h>
#endif

#define IDM_ROLE "PULSE"
#define IDM_VERSION "0.37.1 USER SOUNDS"
#define NTRACK 8
#define MAXSTEPS 16
#define NPAT 16                          /* patterns A1 .. D4 */
#define NCHAIN 32                        /* the song chain's entries */
#define CHUNK 32u                        /* the clock looks for crossings every 32 samples (0.7 ms) */

/* ------------------------------------------------------------------ settings --- */
typedef struct {
    uint8_t sound, note, steps, warp;    /* sound: SOUND[]; note: the sound's; warp 0..127: 64 even */
    uint16_t hits;                       /* bit k: step k is a hit */
    uint8_t speed, arot;                 /* speed: SPEED_P/Q index (5: once a bar); arot 0..8: -4..+4 steps a turn */
    uint8_t chance, snap, level, mute;
    uint8_t solo, rot;                   /* rot: how far ROTATE has turned the pattern (for its readout) */
    uint8_t knob[4];                     /* its sound's knobs */
    uint8_t lock[MAXSTEPS];              /* a step's own sound: 0 none, else SOUND index + 1 */
    uint8_t sknob[MAXSTEPS][4];          /* a step's own knobs: KNOB_FREE (the knob as its sound has it), else 0..127 */
    uint8_t ratchet, cond, offset, trig, ramp, rsv;   /* the track's TRIG and TIME values (offset, ramp: 64 none) */
    uint8_t st[MAXSTEPS][8];             /* a step's own TRIG and TIME values (SF_*): KNOB_FREE (the track's), or its own */
    /* --- from 0.10: every field from here on is 0 by default (a track converted from before reads as plain) --- */
    uint8_t env_a, env_h, env_d;         /* ENV AMP: attack, hold, decay (decay 0: none, the sound's own length) */
    int8_t env_f;                        /* how far the envelope opens the filter, -64..63 (0 none) */
    uint8_t f_type, f_cut, f_res, f_drive;   /* FILTER: 0 off, 1 LP, 2 HP, 3 BP */
    int8_t eq_lo, eq_mid, eq_hi, eq_freq;    /* EQ: -63..63 each (0 flat; freq: the mid's, 0 = 1 kHz) */
    struct {                             /* LFO 1, 2 (0.11): every field 0 by default (a sine, a bar, no depth, off) */
        uint8_t shape, dest, mode, rsv;  /* SHAPE (LS_*), its destination (LD_*: 0 none), MODE (LM_*) */
        int8_t rate, depth;              /* RATE: 0 a bar, -4 (16 bars) .. 5 (1/32), 6.. free (0.1 .. 20 Hz); -63..63 */
    } lfo[2];
    int8_t pan, width;                   /* PAN (0.12): -64 left .. 63 right; WIDTH -64 mono .. 63 twice (0: as it is) */
    uint8_t snd_dly, snd_rev;            /* FX (0.13): its sends into the delay and the reverb, 0..127 */
    uint8_t crush_bits, crush_rate;      /* FX: CRUSH, the track's own (0 off): fewer bits, a lower rate */
    uint8_t sfx[MAXSTEPS][4];            /* a step's own FX (0.14, EDIT's FX page): DLY, REV, PAN, BITS; 0 the track's,
                                          * else 1 + the value (PAN: 65 + it): from that hit to the next */
    uint8_t ep_on;                       /* (0.21) a track on FM DRUM or NOISE2: 1 once ep holds its sound */
    uint8_t ep[16];                      /* its engine's sixteen parameters, every one its own (bank.c, NEP) */
    uint8_t slp[MAXSTEPS][2];            /* a step's own parameters: which (four nibbles), their values in sknob */
    uint8_t pks[16], pkl[16];            /* (0.24, read once: into pkb, 0.25) T1's: its pattern's PUNCH lane, a step's
                                          * PUNCH (1 + PK_*, 0 none) and how many steps it held */
    uint8_t pkb[32];                     /* (0.25) T1's only: its pattern's PUNCH lane, each PUNCH's 16 steps a bit each
                                          * (PUNCH i: bytes 2i, 2i + 1), any of them at once */
    uint8_t gen_dest, gen_lock, gen_len, gen_range;   /* (0.27) GEN, a Turing machine: what it drives (GD_*, 0 off),
                                          * LOCK (127 a loop, 0 new each time), LENGTH (2..16; 0: 8), RANGE */
    uint8_t usr;                         /* (0.37) the user sound it's on (1 + its slot, 0 none: a sound of the bank) */
    uint8_t future[4];                   /* room for what comes, 0 its default: no conversion then */
} track_t;
enum { LS_SINE, LS_TRI, LS_SAWUP, LS_SAWDN, LS_SQUARE, LS_SH, LS_DRIFT, NSHAPE };
enum { LM_FREE, LM_RETRIG, LM_ONCE, NLMODE };
enum { LD_OFF, LD_K1, LD_K2, LD_K3, LD_K4, LD_PITCH, LD_VOL, LD_CHANCE, LD_CUT, LD_RES, LD_DRIVE, LD_ATTACK, LD_DECAY,
       LD_ENVF, LD_EQLO, LD_EQMID, LD_EQHI, LD_EQFREQ, LD_WARP, LD_STEPS, LD_FILL, LD_SPEED, LD_PAN, LD_WIDTH, LD_DLY, LD_REV, LD_BITS,
       LD_RATE, LD_P1, LD_GLOCK = LD_P1 + 16, LD_GRANGE, NDEST };   /* LD_P1 ..: a track's own sixteen (0.21); (0.31) GEN's LOCK, RANGE */
#define LFO_RATE_MIN (-4)
#define LFO_RATE_MAX 15
/* the order DEST turns through: the sound, ENV's chain, the stereo field, FX, then the ring */
static const uint8_t DEST_ORDER[NDEST] = {LD_OFF, LD_K1, LD_K2, LD_K3, LD_K4, LD_P1, LD_P1 + 1, LD_P1 + 2, LD_P1 + 3,
                                          LD_P1 + 4, LD_P1 + 5, LD_P1 + 6, LD_P1 + 7, LD_P1 + 8, LD_P1 + 9, LD_P1 + 10,
                                          LD_P1 + 11, LD_P1 + 12, LD_P1 + 13, LD_P1 + 14, LD_P1 + 15, LD_PITCH, LD_VOL, LD_CHANCE, LD_ATTACK,
                                          LD_DECAY, LD_ENVF, LD_CUT, LD_RES, LD_DRIVE, LD_EQLO, LD_EQMID, LD_EQHI,
                                          LD_EQFREQ, LD_PAN, LD_WIDTH, LD_DLY, LD_REV, LD_BITS, LD_RATE,
                                          LD_WARP, LD_STEPS, LD_FILL, LD_SPEED, LD_GLOCK, LD_GRANGE};
static uint32_t idm_dest_pos(uint32_t d)
{
    uint32_t i;
    for (i = 0; i < NDEST; i++)
        if (DEST_ORDER[i] == d)
            return i;
    return 0;
}

static volatile float lfo_mod[NTRACK][NDEST];   /* what the LFOs send each destination now, -1..1 (the LFOs, below) */
/* each ring as it plays: its STEPS, SPEED and hits with the LFOs on them (the track's own, with none); SPEED changes
 * at a bar line where its new turn starts, STEPS at the end of a turn, FILL at once (the clock, below) */
static volatile uint8_t trk_steps[NTRACK], trk_speed[NTRACK];
static volatile uint16_t trk_hitsnow[NTRACK];
static volatile uint16_t trk_visit[NTRACK];
static uint16_t trk_hitsreal[NTRACK];    /* (0.27) the pattern's hits (FILL's), GEN or not */   /* (0.27) the steps the clock calls at: the hits, or with GEN on all of them */
static uint16_t gen_reg[NTRACK] = {0x9E37u, 0x4A1Bu, 0x7C55u, 0x2D93u, 0xB1E5u, 0x5F21u, 0xE38Du, 0x16C7u};
/* (0.30) CHOP: the GEN page's keys, held, juggle the beat (every track). One key: the playhead jumps to that 16th and
 * plays on from there; two or more: the 16ths between the outer two, looped; let go: back where it would have been.
 * The UI sets the keys (chop_mode, chop_a, chop_b) and counts each change (chop_seq); the clock plays the new start at
 * once and then each step it passes from there (chop_cnt). */
static volatile uint8_t chop_mode, chop_a, chop_b, chop_seq;   /* (mode: 0 off, 1 jump, 2 loop) */
static uint8_t chop_seen[NTRACK];
static uint16_t chop_cnt[NTRACK];
static uint8_t gen_v[NTRACK][MAXSTEPS];  /* (0.27) GEN's value at each step, as it last passed (0..255) */
static volatile uint16_t gen_play[NTRACK];    /* (0.27) GEN on HITS: the steps it played, last time round */
enum { GD_OFF, GD_HITS, GD_PITCH, GD_SOUND, GD_VOL, GD_P1 };   /* GD_P1 ..: K1..K4, or the sixteen */
#define GD_ORDER 22u                     /* (0.30) GEN on ORDER: which step plays (after HITS on K3; past the sixteen in a song) */
static uint8_t idm_mod7(int32_t v, float m, float span, int32_t lo, int32_t hi)   /* v moved by m (-1..1) of span */
{
    return (uint8_t)clamp(v + (int32_t)(m * span + (m >= 0.0f ? 0.5f : -0.5f)), lo, hi);
}

typedef char track_size_check[sizeof(track_t) == 448u ? 1 : -1];   /* a pattern is one store object (3,584 B) */
#define KNOB_FREE 0xFFu
/* a step's TRIG and TIME values (EDIT's second and third pages, K1..K4 each): pitch is 64 + semitones from the
 * track's note; offset and ramp 64 none */
enum { SF_PITCH, SF_VOL, SF_CHANCE, SF_RATCHET, SF_COND, SF_OFFSET, SF_TRIG, SF_RAMP, NSF };
/* conditions: when a hit plays, by the loop (a turn of its ring) since PLAY, or the hit before it */
enum { C_ALWAYS, C_1_2, C_2_2, C_1_3, C_2_3, C_3_3, C_1_4, C_2_4, C_3_4, C_4_4, C_FIRST, C_NOTFIRST, C_PREV, C_NOTPREV, NCOND };
static const char *const COND_NAME[NCOND] = {"ALWAYS", "1:2", "2:2", "1:3", "2:3", "3:3", "1:4", "2:4", "3:4", "4:4",
                                             "FIRST", "NOT 1ST", "PREV", "NOT PRE"};
static const uint8_t COND_A[NCOND] = {0, 1, 2, 1, 2, 3, 1, 2, 3, 4}, COND_B[NCOND] = {0, 2, 2, 3, 3, 3, 4, 4, 4, 4};
typedef struct {
    uint32_t magic;
    uint8_t bpm, swing, tune, volume;    /* CLOCK */
    uint8_t density, groove, mutate, cutoff;   /* ORBITS: the macros */
    uint8_t rnd_depth, rnd_what, rnd_who, drift;   /* CHANCE */
    uint8_t sel, pat, song_on, song_len; /* the pattern playing (0..15: A1 .. D4); song mode; the chain's length */
    uint8_t chain_pat[NCHAIN], chain_rep[NCHAIN];   /* the chain: each entry a pattern, played chain_rep bars */
    uint8_t mix_level[NTRACK], mix_mute[NTRACK], mix_solo[NTRACK];   /* the mixer, the same in every pattern */
    uint8_t clk_out, ch_in, ch_out, pk_ch; /* MIDI (0.11): clock out on; notes in, out: a channel 1..16 (0 none);
                                          * PADS (0.20): PUNCH played from a pad controller, its channel */
    uint8_t fx_init;                     /* FX (0.13): 1 once its defaults are in (0: settings from before it) */
    uint8_t dly_time, dly_fb, dly_tone, dly_spread;   /* the delay: a time (FX_TIME_NAME), feedback, tone, ping-pong */
    uint8_t rev_size, rev_decay, rev_damp, dly_rev;   /* the reverb: size, decay, damping; the delay into it */
    uint8_t punch_init;                  /* PUNCH (0.14): 1 once its defaults are in */
    uint8_t pk_sweep, pk_reso, pk_crush, pk_throw;   /* its sweeps' time, their resonance, its crush, THROW's feedback */
    uint8_t song_slot;                   /* SONGS (0.16): the song last loaded or saved: 1..8 a slot, 9.. a demo
                                          * (SONG_DEMO0 + d), SONG_INIT (0.17) the plain one; 0 none */
    uint8_t pk_base;                     /* PADS (0.20): the note of pad 1 (PUNCH's first key; 0: C2, 36) */
    uint8_t usb_host;                    /* PADS (0.20): the USB port a host to a controller (not a computer; till a
                                          * restart, 0.21.1) */
    uint8_t future[11];
    track_t trk[NTRACK];                 /* the live tracks (the pattern playing): not saved here (its pattern is) */
} settings_t;
#define SET_SAVED ((uint32_t)offsetof(settings_t, trk))   /* what OBJ_SETTINGS keeps */
#define SET_MAGIC 0x49444D55u            /* "IDMU": 0.10, a track's ENV; the patterns one an object */
#define SET_MAGIC_V08 0x49444D53u        /* "IDMS": 0.8, converted too */
static settings_t set;
static uint8_t set_dirty;

/* the patterns: each the eight tracks (their mixer state, level mute solo, stays the live tracks'). The live tracks
 * (set.trk) are the playing pattern's working copy: switching stores them into their slot first. Eight store
 * objects, two patterns each (an object holds 3840 bytes at most); in the pool (big RAM the app's own doesn't count). */
#define NBANK NPAT                       /* (a pattern an object) */
static track_t pat[NPAT][NTRACK] PLAT_POOL;
static uint32_t pat_saved[NBANK];        /* each pattern's checksum as last saved (saves only what changed) */
#define BANK_OBJ(i) ((uint32_t)OBJ_PAT_0 + (uint32_t)(i))
static volatile int8_t pat_next = -1;    /* the pattern queued for the bar's end (-1: none) */
static volatile uint8_t song_pos, song_rep, song_started, song_from;   /* song_from: the entry PLAY starts at */

#define NSPEED 11
static const uint8_t SPEED_P[NSPEED] = {1, 1, 1, 2, 3, 1, 4, 3, 2, 3, 4};
static const uint8_t SPEED_Q[NSPEED] = {4, 3, 2, 3, 4, 1, 3, 2, 1, 1, 1};
static const char *const SPEED_NAME[NSPEED] = {"1/4", "1/3", "1/2", "2/3", "3/4", "1", "4/3", "3/2", "2", "3", "4"};
static const char *const WHAT_NAME[4] = {"SOUND", "HITS", "STEPS", "ALL"};

/* the tracks' first sounds (one from most families, none of them loud) and rings; only T1 starts with hits */
static const char *const TRACK_SOUND[NTRACK] = {"TIGHT", "CLAP", "PLATE", "CHIRP", "PING", "HAT CL", "TICK", "GLITCH"};
static const uint8_t TRACK_STEPS[NTRACK] = {16, 16, 12, 16, 5, 16, 6, 7};

static void idm_set_sound(track_t *s, uint32_t snd)   /* a track takes a sound: its note and its knobs */
{
    uint32_t k;
    s->usr = 0;                          /* (0.37: a sound of the bank, not a user sound) */
    s->sound = (uint8_t)(snd % NSOUND);
    s->note = SOUND[s->sound].note;
    for (k = 0; k < 4u; k++)
        s->knob[k] = SOUND[s->sound].knob[k];
    bank_ep_of(s->sound, s->ep);         /* (an engine of sixteen: its own, from the sound's) */
    s->ep_on = (uint8_t)(bank_eng(s->sound) != ENG_CLASSIC);
    for (k = 0; k < MAXSTEPS; k++)       /* the steps on the track's own sound: their own knobs meant the old one's */
        if (!s->lock[k])
            s->sknob[k][0] = s->sknob[k][1] = s->sknob[k][2] = s->sknob[k][3] = KNOB_FREE;
}

/* (0.37) the USER sounds: a track's whole sound kept (the sound, its knobs or sixteen, ENV, FILTER, EQ, PAN, the sends,
 * CRUSH), 32 of them, named; SEL + SAVE keeps the selected track's (onto its own user sound, if it's on one), PRESET
 * finds them after the last family. In the store (OBJ_USER), for every song */
#define NUSER 32u
typedef struct {
    uint8_t used, sound, note, ep_on;
    uint8_t knob[4], ep[16];
    uint8_t env_a, env_h, env_d;
    int8_t env_f;
    uint8_t f_type, f_cut, f_res, f_drive;
    int8_t eq_lo, eq_mid, eq_hi, eq_freq, pan, width;
    uint8_t snd_dly, snd_rev, crush_bits, crush_rate;
    char name[8];
    uint8_t rsv[14];
} usnd_t;                                /* (64 bytes) */
static usnd_t ubank[NUSER] PLAT_POOL;
typedef char usnd_size_ok[sizeof(usnd_t) == 64u ? 1 : -1];
static int idm_usr_ok(const track_t *s)  /* on a user sound still (its sound the one it was kept on) */
{
    return s->usr && s->usr <= NUSER && ubank[s->usr - 1u].used && ubank[s->usr - 1u].sound == s->sound;
}
static const char *idm_tname(const track_t *s)   /* the track's sound's name: a user sound's own */
{
    static char nm[9];
    if (!idm_usr_ok(s))
        return SOUND[s->sound].name;
    memcpy(nm, ubank[s->usr - 1u].name, 8);
    nm[8] = 0;
    return nm;
}
static const char *idm_sname(const track_t *s, uint32_t snd)   /* a sound by name: the track's own, a user sound's */
{
    return snd == s->sound ? idm_tname(s) : SOUND[snd % NSOUND].name;
}
static void idm_usr_apply(track_t *s, uint32_t u)   /* a track takes user sound u, everything it kept */
{
    const usnd_t *x = &ubank[u % NUSER];
    idm_set_sound(s, x->sound);
    s->note = x->note;
    memcpy(s->knob, x->knob, 4);
    memcpy(s->ep, x->ep, 16);
    s->ep_on = x->ep_on;
    s->env_a = x->env_a, s->env_h = x->env_h, s->env_d = x->env_d, s->env_f = x->env_f;
    s->f_type = x->f_type, s->f_cut = x->f_cut, s->f_res = x->f_res, s->f_drive = x->f_drive;
    s->eq_lo = x->eq_lo, s->eq_mid = x->eq_mid, s->eq_hi = x->eq_hi, s->eq_freq = x->eq_freq;
    s->pan = x->pan, s->width = x->width;
    s->snd_dly = x->snd_dly, s->snd_rev = x->snd_rev, s->crush_bits = x->crush_bits, s->crush_rate = x->crush_rate;
    s->usr = (uint8_t)(u % NUSER + 1u);
}
static int32_t idm_usr_next(int32_t from, int32_t dir)   /* the next user sound kept, from slot from (-1: none) */
{
    int32_t i;
    for (i = from + dir; i >= 0 && i < (int32_t)NUSER; i += dir)
        if (ubank[i].used)
            return i;
    return -1;
}
static int idm_usr_keep_at(const track_t *s, int32_t u);
static int idm_usr_keep(const track_t *s)   /* SEL + SAVE: the track's sound kept (-1 the bank full; else the slot) */
{
    return idm_usr_keep_at(s, idm_usr_ok(s) ? (int32_t)s->usr - 1 : -1);
}
static int idm_usr_keep_at(const track_t *s, int32_t u)   /* into slot u (-1: the first free) */
{
    usnd_t *x;
    int32_t i;
    if (u < 0)
        for (i = 0; i < (int32_t)NUSER && u < 0; i++)
            if (!ubank[i].used)
                u = i;
    if (u < 0)
        return -1;
    x = &ubank[u];
    if (!x->used || x->sound != s->sound) {   /* (a new one: its sound's name, and its place) */
        const char *b = idm_tname(s);
        uint32_t n = 0, q = (uint32_t)u + 1u;
        memset(x->name, 0, 8);
        while (b[n] && n < 5u && b[n] != ' ')
            x->name[n] = b[n], n++;
        if (q >= 10u)
            x->name[n++] = (char)('0' + q / 10u);
        x->name[n] = (char)('0' + q % 10u);
    }
    x->used = 1;
    x->sound = s->sound, x->note = s->note, x->ep_on = s->ep_on;
    memcpy(x->knob, s->knob, 4);
    memcpy(x->ep, s->ep, 16);
    x->env_a = s->env_a, x->env_h = s->env_h, x->env_d = s->env_d, x->env_f = s->env_f;
    x->f_type = s->f_type, x->f_cut = s->f_cut, x->f_res = s->f_res, x->f_drive = s->f_drive;
    x->eq_lo = s->eq_lo, x->eq_mid = s->eq_mid, x->eq_hi = s->eq_hi, x->eq_freq = s->eq_freq;
    x->pan = s->pan, x->width = s->width;
    x->snd_dly = s->snd_dly, x->snd_rev = s->snd_rev, x->crush_bits = s->crush_bits, x->crush_rate = s->crush_rate;
    return u;
}

static void idm_fx_defaults(void)        /* (the same for settings from before FX: fx_init 0) */
{
    set.fx_init = 1;
    set.dly_time = 7;                    /* 1/8D */
    set.dly_fb = 60;
    set.dly_tone = 80;
    set.dly_spread = 90;
    set.rev_size = 90;
    set.rev_decay = 70;
    set.rev_damp = 60;
    set.dly_rev = 0;
}

static void idm_settings_defaults(void)
{
    uint32_t t;
    set.magic = SET_MAGIC;
    for (t = 0; t < NTRACK; t++) {
        track_t *s = &set.trk[t];
        uint32_t k;
        s->steps = TRACK_STEPS[t];
        s->warp = 64;
        s->hits = t == 0u ? 0x1111u : 0u;
        s->speed = 5;
        s->arot = 4;
        s->chance = 127;
        s->snap = 1;
        s->level = 110;
        s->mute = s->solo = s->rot = 0;
        for (k = 0; k < MAXSTEPS; k++) {
            uint32_t f;
            s->lock[k] = 0;
            s->sknob[k][0] = s->sknob[k][1] = s->sknob[k][2] = s->sknob[k][3] = KNOB_FREE;
            for (f = 0; f < NSF; f++)
                s->st[k][f] = KNOB_FREE;
        }
        s->ratchet = 1;
        s->cond = C_ALWAYS;
        s->offset = 64;
        s->trig = 0;
        s->ramp = 64;
        s->rsv = 0;
        idm_set_sound(s, bank_find(TRACK_SOUND[t]));
    }
    set.bpm = 128;
    set.swing = 0;
    set.tune = 12;
    set.volume = 110;
    set.density = 127;
    set.groove = 64;
    set.mutate = 0;
    set.cutoff = 127;
    set.rnd_depth = 48;
    set.rnd_what = 0;
    set.rnd_who = 0;
    set.drift = 0;
    set.sel = 0;
    set.pat = 0;
    set.song_on = 0;
    set.song_len = 0;
    for (t = 0; t < NCHAIN; t++) {
        set.chain_pat[t] = 0;
        set.chain_rep[t] = 1;
    }
    for (t = 0; t < NTRACK; t++) {
        set.mix_level[t] = set.trk[t].level;
        set.mix_mute[t] = set.mix_solo[t] = 0;
    }
}

static int idm_track_ok(const track_t *s)
{
    uint32_t k;
    if (s->sound >= NSOUND || s->steps < 1u || s->steps > MAXSTEPS || s->speed >= NSPEED || s->arot > 8u
        || s->chance > 127u || s->warp > 127u || s->rot >= s->steps)
        return 0;
    for (k = 0; k < 4u; k++)
        if (s->knob[k] > 127u)
            return 0;
    for (k = 0; k < MAXSTEPS; k++)
        if (s->lock[k] > NSOUND)
            return 0;
    for (k = 0; k < MAXSTEPS * 4u; k++)
        if (s->sknob[k / 4u][k % 4u] > 127u && s->sknob[k / 4u][k % 4u] != KNOB_FREE)
            return 0;
    if (s->ratchet < 1u || s->ratchet > 8u || s->cond >= NCOND || s->offset > 127u || s->trig > 2u * NTRACK || s->ramp > 127u)
        return 0;
    for (k = 0; k < MAXSTEPS * NSF; k++) {
        uint32_t v = s->st[k / NSF][k % NSF], f = k % NSF;
        if (v == KNOB_FREE)
            continue;
        if ((f == SF_PITCH && (v < 40u || v > 88u)) || (f == SF_RATCHET && (v < 1u || v > 8u)) || (f == SF_COND && v >= NCOND)
            || (f == SF_TRIG && v > 2u * NTRACK) || v > 127u)
            return 0;
    }
    return 1;
}

static int idm_settings_ok(void)
{
    uint32_t t;
    if (set.magic != SET_MAGIC || set.bpm < 60u || set.bpm > 200u || set.sel >= NTRACK || set.tune > 24u
        || set.rnd_what > 3u || set.rnd_who > 1u || set.pat >= NPAT || set.song_len > NCHAIN || set.song_on > 1u)
        return 0;
    for (t = 0; t < NCHAIN; t++)
        if (set.chain_pat[t] >= NPAT || set.chain_rep[t] < 1u || set.chain_rep[t] > 16u)
            return 0;
    for (t = 0; t < NTRACK; t++)
        if (set.mix_level[t] > 127u || set.mix_mute[t] > 1u || set.mix_solo[t] > 1u)
            return 0;
    return 1;                            /* (the tracks: their patterns, checked as they load) */
}
static uint32_t idm_count(uint16_t m)
{
    uint32_t n = 0;
    while (m) {
        n += m & 1u;
        m >>= 1;
    }
    return n;
}
static uint16_t idm_mask(uint32_t steps) { return (uint16_t)((1u << steps) - 1u); }
static uint16_t idm_turn(uint16_t m, uint32_t steps, int32_t by)   /* the pattern turned by steps (wrapping) */
{
    uint32_t i, out = 0;
    by = ((by % (int32_t)steps) + (int32_t)steps) % (int32_t)steps;
    for (i = 0; i < steps; i++)
        if (m >> i & 1u)
            out |= 1u << ((i + (uint32_t)by) % steps);
    return (uint16_t)out;
}
static void idm_turn_trk(track_t *s, int32_t by)   /* the hits turned, and the steps' sounds and knobs with them */
{
    uint8_t was[MAXSTEPS], wk[MAXSTEPS][4], ws[MAXSTEPS][NSF], wx[MAXSTEPS][4];
    uint32_t i, j;
    by = ((by % (int32_t)s->steps) + (int32_t)s->steps) % (int32_t)s->steps;
    s->hits = idm_turn(s->hits, s->steps, by);
    for (i = 0; i < s->steps; i++) {
        was[i] = s->lock[i];
        for (j = 0; j < 4u; j++) {
            wk[i][j] = s->sknob[i][j];
            wx[i][j] = s->sfx[i][j];
        }
        for (j = 0; j < NSF; j++)
            ws[i][j] = s->st[i][j];
    }
    for (i = 0; i < s->steps; i++) {
        uint32_t to = (i + (uint32_t)by) % s->steps;
        s->lock[to] = was[i];
        for (j = 0; j < 4u; j++) {
            s->sknob[to][j] = wk[i][j];
            s->sfx[to][j] = wx[i][j];
        }
        for (j = 0; j < NSF; j++)
            s->st[to][j] = ws[i][j];
    }
}
static uint16_t idm_euclid(uint32_t fill, uint32_t steps)          /* fill hits as evenly as they go */
{
    uint32_t i, out = 0;
    for (i = 0; i < steps; i++)
        if ((i * fill) % steps < fill)
            out |= 1u << i;
    return (uint16_t)out;
}

/* where step k sits on its ring, 0..1 of a turn: even spacing bent by WARP (and the GROOVE macro), maybe snapped */
static float idm_step_at(uint32_t ti, uint32_t k)   /* (a live track: its ring as it plays) */
{
    const track_t *s = &set.trk[ti];
    uint32_t n = trk_steps[ti] ? trk_steps[ti] : s->steps, sp = trk_speed[ti];
    float x = (float)k / (float)n;
    uint32_t off = s->st[k % MAXSTEPS][SF_OFFSET] != KNOB_FREE ? s->st[k % MAXSTEPS][SF_OFFSET] : s->offset;
    float w = ((float)idm_mod7(s->warp, lfo_mod[ti][LD_WARP], 64.0f, 0, 127) - 64.0f) / 64.0f * 0.85f
              + ((float)set.groove - 64.0f) / 64.0f * 0.5f;
    w = fm_clampf(w, -0.92f, 0.92f);
    x += w * fm_sin_turns(x) * 0.15915494f;                  /* x + w sin(2 pi x) / (2 pi): still in order */
    if (s->snap) {                                            /* to the 32nds this ring's turn spans */
        float g = fm_floorf(32.0f * (float)SPEED_Q[sp] / (float)SPEED_P[sp] + 0.5f);
        x = fm_floorf(x * g + 0.5f) / g;
        if (x >= 1.0f)
            x -= 1.0f;
    }
    if (off != 64u) {                    /* OFFSET: early or late, up to half a step (after the snap) */
        x += ((float)off - 64.0f) / 64.0f * 0.5f / (float)n;
        x -= fm_floorf(x);
    }
    return x;
}

/* ---------------------------------------------------------------- the clock --- */
static volatile uint8_t playing;
static uint32_t bar_n;                   /* bars since PLAY */
static float bar_frac;                   /* 0..1 within the bar */
static volatile float trk_phase[NTRACK]; /* each ring's turn now, 0..1 (the screen draws from it) */
static volatile float trk_pulse[NTRACK]; /* each track's last hit, falling */
static volatile float trk_peak[NTRACK];  /* (0.31.1) each track's level out of its chain (the MIXER's meters), falling */
static uint16_t cpu_hits;                /* (0.34, the CPU page) hits fired this block */
static uint8_t cpu_bar;                  /* (0.34) a bar turned this block (2: and the pattern changed) */
#define CLK_IN 2u                        /* (0.36, clock in) set.clk_out: 0 off, 1 out, 2 in */
static volatile float ext_bpm, ext_trim = 1.0f;   /* (the audio's: the tempo it plays, 0 its own) */
static volatile uint32_t trk_hits[NTRACK];
static volatile int8_t trk_last[NTRACK]; /* the step that fired last */
static uint8_t trk_prev[NTRACK];         /* did the track's last hit play (the PREV conditions) */
typedef struct {                         /* a ratchet's repeats still to come, in the track's turn */
    float at, iv;
    uint8_t left, n, kn[4];
    uint8_t isep, ep[16];                /* (0.21) a track's own sixteen, as its hit had them */
    uint16_t snd;
    int16_t note;
    float vel, r;
} ratchet_t;
static ratchet_t trk_rat[NTRACK];
static volatile uint8_t env_trig[NTRACK];   /* a hit on the track: its envelope starts again (at the next chunk) */
static volatile uint32_t bars_seen;      /* bars completed: the main loop mutates on each */
static uint32_t seed = 0x2F6E2B1u;
static uint32_t idm_rand(void)
{
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}

static float idm_swung(float b)          /* real time in the bar to musical time: the 16th off-beats come late */
{
    float e = b * 8.0f, seg = fm_floorf(e), u = e - seg, s0 = 0.5f + (float)set.swing / 127.0f * 0.17f;
    u = u < s0 ? u * 0.5f / s0 : 0.5f + (u - s0) * 0.5f / (1.0f - s0);
    return (seg + u) / 8.0f;
}

static float idm_ring_phase(uint32_t t, uint32_t bar, float frac)   /* its turn: P/Q turns a bar, exact */
{
    uint32_t p = SPEED_P[trk_speed[t]], q = SPEED_Q[trk_speed[t]];
    float ph = ((float)(p * (bar % q)) + (float)p * frac) / (float)q;
    return ph - fm_floorf(ph);
}

static int idm_lfo_on(uint32_t t, uint32_t d)   /* an LFO of track t's reaches d */
{
    const track_t *s = &set.trk[t];
    return (s->lfo[0].dest == d && s->lfo[0].depth) || (s->lfo[1].dest == d && s->lfo[1].depth);
}
static int32_t idm_round(float x) { return (int32_t)(x + (x >= 0.0f ? 0.5f : -0.5f)); }
static uint32_t idm_speed_to(uint32_t t)  { return (uint32_t)clamp((int32_t)set.trk[t].speed + idm_round(lfo_mod[t][LD_SPEED] * 5.0f), 0, NSPEED - 1); }
static uint32_t idm_steps_to(uint32_t t)  { return (uint32_t)clamp((int32_t)set.trk[t].steps + idm_round(lfo_mod[t][LD_STEPS] * 8.0f), 1, MAXSTEPS); }

/* FILL under an LFO: the pattern with hits added among its rests, or taken from its hits, evenly either way (the
 * first kept), so the pattern you wrote is what it swings around */
static uint16_t idm_fill_to(uint16_t h, uint32_t n, uint32_t want)
{
    uint32_t have = idm_count(h), i, m = 0;
    uint8_t pos[MAXSTEPS];
    uint16_t sel, out;
    if (want == have)
        return h;
    for (i = 0; i < n; i++)
        if ((h >> i & 1u) == (want < have ? 1u : 0u))
            pos[m++] = (uint8_t)i;
    if (want > have) {
        sel = idm_euclid(want - have, m);
        out = h;
    } else {
        sel = idm_euclid(want, m);
        out = 0;
    }
    for (i = 0; i < m; i++)
        if (sel >> i & 1u)
            out |= (uint16_t)(1u << pos[i]);
    return out;
}
static void idm_hits_live(uint32_t t)
{
    const track_t *s = &set.trk[t];
    uint32_t n = trk_steps[t];
    uint16_t h = (uint16_t)(s->hits & idm_mask(n));
    if (idm_lfo_on(t, LD_FILL)) {
        uint32_t have = idm_count(h);
        h = idm_fill_to(h, n, (uint32_t)clamp((int32_t)have + idm_round(lfo_mod[t][LD_FILL] * (float)n), 0, (int32_t)n));
    }
    trk_visit[t] = s->gen_dest || chop_mode ? (uint16_t)idm_mask(n) : h;   /* (0.27) GEN, (0.30) CHOP: every step clocks it */
    trk_hitsnow[t] = s->gen_dest == GD_HITS ? (uint16_t)(gen_play[t] & idm_mask(n)) : h;
    gen_play[t] &= (uint16_t)idm_mask(n);
    trk_hitsreal[t] = h;
}
static void idm_seq_idle(uint32_t t)     /* stopped: the rings as the LFOs have them now */
{
    trk_speed[t] = (uint8_t)idm_speed_to(t);
    trk_steps[t] = (uint8_t)idm_steps_to(t);
    idm_hits_live(t);
}

static int idm_audible(uint32_t t)
{
    uint32_t i, any = 0;
    for (i = 0; i < NTRACK; i++)
        any |= set.trk[i].solo;
    return any ? set.trk[t].solo : !set.trk[t].mute;
}

/* step k's sound (a locked one, or the track's) and its four knobs: its own where set, else its sound's (a locked
 * sound's preset values, or the track's knobs) */
static uint32_t idm_step_knobs(const track_t *s, uint32_t k, uint8_t *kn)
{
    uint32_t lk = s->lock[k % MAXSTEPS], i;
    const uint8_t *base = lk ? SOUND[lk - 1u].knob : s->knob;
    if (bank_eng(s->sound)) {            /* (0.21) a track of its own sixteen: sknob holds a step's own of those */
        if (lk)
            for (i = 0; i < 4u; i++)
                kn[i] = base[i];
        else
            bank_ep_knobs(s->sound, s->ep, kn);
        return lk ? lk - 1u : s->sound;
    }
    for (i = 0; i < 4u; i++)
        kn[i] = s->sknob[k % MAXSTEPS][i] != KNOB_FREE ? s->sknob[k % MAXSTEPS][i] : base[i];
    return lk ? lk - 1u : s->sound;
}

/* ---- a track's own sound (0.21): FM DRUM and NOISE2 keep their sixteen parameters in the track (ep); a step may
 * have four of its own, any four (slp: which, sknob: the values); the LFOs reach every one (LD_P1 ..) ---- */
static uint32_t idm_eng(const track_t *s) { return bank_eng(s->sound); }
static uint32_t idm_slp(const track_t *s, uint32_t k, uint32_t j)   /* step k's lock j: which parameter */
{
    return (uint32_t)(s->slp[k % MAXSTEPS][j >> 1] >> ((j & 1u) * 4u)) & 15u;
}
static int32_t idm_lock_of(const track_t *s, uint32_t k, uint32_t p)   /* step k's lock on parameter p (-1 none) */
{
    uint32_t j;
    for (j = 0; j < 4u; j++)
        if (s->sknob[k % MAXSTEPS][j] != KNOB_FREE && idm_slp(s, k, j) == p)
            return (int32_t)j;
    return -1;
}
static uint32_t idm_ep_at(const track_t *s, uint32_t k, uint32_t p)   /* parameter p on step k (k MAXSTEPS: the track) */
{
    int32_t j = k < MAXSTEPS ? idm_lock_of(s, k, p) : -1;
    return j >= 0 ? s->sknob[k][j] : s->ep[p & 15u];
}
static int idm_lock_set(track_t *s, uint32_t k, uint32_t p, uint32_t v)   /* step k's own p (0: four already) */
{
    int32_t j = idm_lock_of(s, k, p);
    uint32_t i;
    for (i = 0; j < 0 && i < 4u; i++)
        if (s->sknob[k][i] == KNOB_FREE)
            j = (int32_t)i;
    if (j < 0)
        return 0;
    s->slp[k][j >> 1] = (uint8_t)((s->slp[k][j >> 1] & ~(15u << ((j & 1) * 4))) | (p & 15u) << ((j & 1) * 4));
    s->sknob[k][j] = (uint8_t)v;
    return 1;
}
static void idm_ep_play(uint32_t t, const track_t *s, uint32_t k, uint8_t *ep)   /* what a hit of step k plays */
{
    uint32_t p;
    for (p = 0; p < 16u; p++) {
        ep[p] = (uint8_t)idm_ep_at(s, k, p);
        if (lfo_mod[t][LD_P1 + p] != 0.0f)
            ep[p] = idm_mod7(ep[p], lfo_mod[t][LD_P1 + p], 64.0f, 0, 127);
    }
}
static int idm_dest_ok(const track_t *s, uint32_t d)   /* K1..K4 on the four knobs' engines, P1.. on the sixteen */
{
    uint32_t e = idm_eng(s);
    if (d >= LD_K1 && d <= LD_K4)
        return e == ENG_CLASSIC;
    if (d >= LD_P1 && d < LD_P1 + 16u)
        return (int)bank_ep_used(e, d - LD_P1);
    return 1;
}
static uint32_t idm_dest_next(const track_t *s, uint32_t d, int32_t dir)   /* DEST turned a click */
{
    int32_t i = (int32_t)idm_dest_pos(d);
    do
        i += dir;
    while (i > 0 && i < (int32_t)NDEST && !idm_dest_ok(s, DEST_ORDER[i]));
    return i <= 0 ? LD_OFF : i >= (int32_t)NDEST ? d : DEST_ORDER[i];
}
static void idm_ep_fix(track_t *s)       /* a track on an engine of sixteen from before 0.21: its sound's, its knobs */
{
    uint32_t i, e = idm_eng(s);
    if (!e || s->ep_on)
        return;
    bank_ep_of(s->sound, s->ep);
    for (i = 0; i < 4u; i++)
        s->ep[e == ENG_FMD ? FMD_KNOB[i] : NZV_KNOB[i]] = s->knob[i] <= 127u ? s->knob[i] : s->ep[i];
    for (i = 0; i < MAXSTEPS; i++)       /* (its steps' knobs meant the four: not the parameters' locks) */
        s->sknob[i][0] = s->sknob[i][1] = s->sknob[i][2] = s->sknob[i][3] = KNOB_FREE;
    s->ep_on = 1;
}
/* track t's sound, as the track has it (k MAXSTEPS) or its step k: the engine of sixteen, or the four knobs */
static void idm_hit_trk(uint32_t t, const track_t *s, uint32_t k, uint32_t snd, int32_t note, float vel, const uint8_t *kn)
{
    if (idm_eng(s) && snd == s->sound) {
        uint8_t ep[16];
        idm_ep_play(t, s, k, ep);
        bank_hit_ep(t, snd, note, vel, ep);
    } else
        bank_hit(t, snd, note, vel, kn);
}

/* (0.35) a step copied: everything it has of its own, and what it plays (the sound and knobs of its track) */
static struct {
    uint8_t ok, sound, eng, lock, knob[4], sknob[4], st[8], sfx[4], slp[2];
} clip;
static void idm_step_copy(const track_t *s, uint32_t k)
{
    k %= MAXSTEPS;
    clip.ok = 1;
    clip.sound = s->sound;
    clip.eng = (uint8_t)bank_eng(s->sound);
    clip.lock = s->lock[k];
    memcpy(clip.knob, s->knob, 4);
    memcpy(clip.sknob, s->sknob[k], 4);
    memcpy(clip.st, s->st[k], 8);
    memcpy(clip.sfx, s->sfx[k], 4);
    memcpy(clip.slp, s->slp[k], 2);
}
static void idm_step_paste(track_t *s, uint32_t k)   /* the copied step onto step k: a hit, sounding as it did */
{
    uint32_t i;
    k %= MAXSTEPS;
    if (!clip.ok)
        return;
    memcpy(s->st[k], clip.st, 8);
    memcpy(s->sfx[k], clip.sfx, 4);
    if (clip.lock || clip.sound != s->sound) {   /* (another track's: its sound, its knobs, locked on) */
        uint32_t snd = clip.lock ? clip.lock - 1u : clip.sound;
        s->lock[k] = snd == s->sound ? 0u : (uint8_t)(snd + 1u);
        for (i = 0; i < 4u; i++)
            s->sknob[k][i] = clip.sknob[i] != KNOB_FREE ? clip.sknob[i] : clip.lock ? KNOB_FREE : clip.knob[i];
        if (bank_eng(snd) && bank_eng(snd) == clip.eng)
            memcpy(s->slp[k], clip.slp, 2);
        else
            s->slp[k][0] = s->slp[k][1] = 0;
    } else {
        s->lock[k] = 0;
        memcpy(s->sknob[k], clip.sknob, 4);
        memcpy(s->slp[k], clip.slp, 2);
    }
    if (k < s->steps)
        s->hits |= (uint16_t)(1u << k);
}
static void idm_step_free(track_t *s, uint32_t k)   /* step k's own knobs cleared */
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        s->sknob[k % MAXSTEPS][i] = KNOB_FREE;
}
static void idm_step_unsound(track_t *s, uint32_t k)   /* (0.31.1) step k's own sound and knobs cleared: the track's again */
{
    k %= MAXSTEPS;
    idm_step_free(s, k);
    s->lock[k] = 0;
    s->slp[k][0] = s->slp[k][1] = 0;
}
static void idm_step_wipe(track_t *s, uint32_t k)   /* (0.31.1) SEL + EDIT: everything step k has of its own gone */
{
    uint32_t i;
    k %= MAXSTEPS;
    idm_step_unsound(s, k);
    for (i = 0; i < NSF; i++)
        s->st[k][i] = KNOB_FREE;
    for (i = 0; i < 4u; i++)
        s->sfx[k][i] = 0;
}

static int idm_step_owned(const track_t *s, uint32_t k)   /* has step k knobs of its own */
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        if (s->sknob[k % MAXSTEPS][i] != KNOB_FREE)
            return 1;
    return 0;
}

/* step k's TRIG or TIME value f: its own, or the track's (pitch: semitones from the track's note, 0 for the track) */
static int32_t idm_sf(const track_t *s, uint32_t k, uint32_t f)
{
    uint32_t v = s->st[k % MAXSTEPS][f];
    if (v != KNOB_FREE)
        return f == SF_PITCH ? (int32_t)v - 64 : (int32_t)v;
    switch (f) {
    case SF_PITCH:
        return 0;
    case SF_VOL:
        return s->level;
    case SF_CHANCE:
        return s->chance;
    case SF_RATCHET:
        return s->ratchet;
    case SF_COND:
        return s->cond;
    case SF_OFFSET:
        return s->offset;
    case SF_TRIG:
        return s->trig;
    default:
        return s->ramp;
    }
}

static int idm_sf_owned(const track_t *s, uint32_t k)   /* has step k TRIG, TIME or FX values of its own */
{
    uint32_t f;
    for (f = 0; f < NSF; f++)
        if (s->st[k % MAXSTEPS][f] != KNOB_FREE)
            return 1;
    return (s->sfx[k % MAXSTEPS][0] | s->sfx[k % MAXSTEPS][1] | s->sfx[k % MAXSTEPS][2] | s->sfx[k % MAXSTEPS][3]) != 0;
}
enum { XF_DLY, XF_REV, XF_PAN, XF_BITS };
/* the FX the last hit set, each track: its step's own (as stored: 0 the track's), held until the next hit */
static volatile uint8_t hit_fx[NTRACK][4];
static int32_t idm_xf(const track_t *s, uint32_t k, uint32_t f)   /* step k's FX f as it plays (its own, or the track's) */
{
    uint32_t v = s->sfx[k % MAXSTEPS][f];
    if (v)
        return f == XF_PAN ? (int32_t)v - 65 : (int32_t)v - 1;
    return f == XF_DLY ? s->snd_dly : f == XF_REV ? s->snd_rev : f == XF_PAN ? s->pan : s->crush_bits;
}

/* the note step k plays: its sound's note, moved as the track's note is moved from its sound's, plus its own PITCH */
static int32_t idm_step_note(const track_t *s, uint32_t k, uint32_t snd)
{
    return (int32_t)SOUND[snd].note + ((int32_t)s->note - (int32_t)SOUND[s->sound].note) + idm_sf(s, k, SF_PITCH);
}

static float idm_ramp(float r, uint32_t i, uint32_t n)   /* a ratchet's i-th hit of n: RAMP falling (r < 0) or rising */
{
    float t = n > 1u ? (float)i / (float)(n - 1u) : 0.0f;
    return r < 0.0f ? 1.0f + r * t : 1.0f - r * (1.0f - t);
}

static int idm_cond(uint32_t t, uint32_t c, int32_t loop)   /* does a hit with condition c play, in this loop */
{
    if (c == C_ALWAYS)
        return 1;
    if (c < C_FIRST)
        return loop >= 0 && (uint32_t)loop % COND_B[c] == (uint32_t)COND_A[c] - 1u;
    if (c == C_FIRST)
        return loop == 0;
    if (c == C_NOTFIRST)
        return loop != 0;
    return c == C_PREV ? trk_prev[t] : !trk_prev[t];
}

/* step k of track t at its gate (x: where it sits in the turn; loop: the turn it is in): its condition, its chance,
 * then its sound, its ratchet's first hit and any track it triggers */
static uint8_t note_off_in[NTRACK];      /* MIDI out: chunks until a track's note goes off (0 none owed) */

static void idm_midi_rt(uint32_t status)  /* a one-byte real-time message (clock, start, stop) out over USB */
{
    plat_midi_send(0x0Fu | status << 8, TO_USB);
}
static void idm_midi_note(uint32_t on, uint32_t ch, uint32_t note, uint32_t vel)
{
    uint32_t st = (on ? 0x90u : 0x80u) | ((ch - 1u) & 15u);
    plat_midi_send((on ? 0x09u : 0x08u) | st << 8 | (note & 127u) << 16 | (vel & 127u) << 24, TO_USB);
}

/* ---------------------------------------------------------------------- LFOs --- */
/* two a track, worked out once a chunk (audio interrupt): lfo_mod[t][dest] is the sum of what reaches each
 * destination, -1..1 (a full depth's sweep). A hit reads it as it fires; the track's chain once a chunk */
static float lfo_ph[NTRACK][2], lfo_out[NTRACK][2], lfo_a[NTRACK][2], lfo_b[NTRACK][2];
static uint32_t lfo_seed = 0x6C8E9CF5u;
static const float LFO_HZ[10] = {0.1f, 0.2f, 0.5f, 1.0f, 2.0f, 3.0f, 5.0f, 8.0f, 12.0f, 20.0f};

static float idm_lfo_rnd(void)           /* -1..1 */
{
    lfo_seed = lfo_seed * 1664525u + 1013904223u;
    return (float)(int32_t)lfo_seed * (1.0f / 2147483648.0f);
}

static float idm_lfo_wave(uint32_t t, uint32_t j, uint32_t shape, float ph)
{
    switch (shape) {
    case LS_TRI:
        return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    case LS_SAWUP:
        return 2.0f * ph - 1.0f;
    case LS_SAWDN:
        return 1.0f - 2.0f * ph;
    case LS_SQUARE:
        return ph < 0.5f ? 1.0f : -1.0f;
    case LS_SH:
        return lfo_b[t][j];
    case LS_DRIFT:                       /* from the last random value to the next, smoothly */
        return lfo_a[t][j] + (lfo_b[t][j] - lfo_a[t][j]) * (0.5f - 0.5f * dsp_sin(ph * 0.5f + 0.25f));
    default:
        return dsp_sin(ph);
    }
}

/* LFO j of track t on by n samples (n 0: as it stands): its phase, a new random value at each turn, its output */
static void idm_lfo_step(uint32_t t, uint32_t j, uint32_t n)
{
    const track_t *s = &set.trk[t];
    int32_t rate = s->lfo[j].rate;
    float ph = lfo_ph[t][j], was = ph;
    if (rate <= 5 && s->lfo[j].mode == LM_FREE) {   /* synced, free-running: locked to the bar */
        float bars = fm_exp2f((float)-rate);
        ph = playing ? ((float)bar_n - 1.0f + bar_frac + (float)n * (float)set.bpm / (SR * 240.0f)) / bars : ph;
        /* (where the bar will be at the chunk's end: a hit on the downbeat hears the new half of a square) */
        ph -= fm_floorf(ph);
    } else if (n) {
        float hz = rate <= 5 ? (float)set.bpm / 240.0f / fm_exp2f((float)-rate) : LFO_HZ[clamp(rate - 6, 0, 9)];
        ph += hz * (float)n / SR;
        if (s->lfo[j].mode == LM_ONCE && ph >= 1.0f)
            ph = 0.9999f;                /* ONCE: ends where it ends */
        ph -= fm_floorf(ph);
    }
    if (ph < was) {                      /* a new turn: the random shapes' next value */
        lfo_a[t][j] = lfo_b[t][j];
        lfo_b[t][j] = idm_lfo_rnd();
    }
    lfo_ph[t][j] = ph;
    lfo_out[t][j] = idm_lfo_wave(t, j, s->lfo[j].shape, ph) * (float)s->lfo[j].depth / 63.0f;
}

static void idm_lfo_sum(uint32_t t)      /* what reaches each of track t's destinations */
{
    const track_t *s = &set.trk[t];
    uint32_t d, j;
    for (d = 0; d < NDEST; d++)
        lfo_mod[t][d] = 0.0f;
    for (j = 0; j < 2u; j++)
        if (s->lfo[j].dest && s->lfo[j].dest < NDEST && s->lfo[j].depth)
            lfo_mod[t][s->lfo[j].dest] += lfo_out[t][j];
}

static void idm_lfo_retrig(uint32_t t)   /* a hit: RETRIG and ONCE LFOs from the start */
{
    const track_t *s = &set.trk[t];
    uint32_t j, any = 0;
    for (j = 0; j < 2u; j++)
        if (s->lfo[j].mode != LM_FREE && s->lfo[j].depth) {
            lfo_ph[t][j] = 0.0f;
            lfo_a[t][j] = lfo_b[t][j];
            lfo_b[t][j] = idm_lfo_rnd();
            idm_lfo_step(t, j, 0);
            any = 1;
        }
    if (any)
        idm_lfo_sum(t);
}

/* ---- (0.27) GEN: a Turing machine for each track. Its register (LENGTH bits) turns a bit at each step of the
 * ring; the bit coming round is flipped by chance: never at LOCK 127 (a loop), half the time at 0 (new each time),
 * now and then between (it slips). Its value (0..255) drives what GEN is set to: HITS (which steps play: RANGE how
 * many), PITCH (a pentatonic offset, RANGE how wide), SOUND (another of the family's, RANGE how many), VOL, or a
 * knob or one of the sixteen (RANGE how far). The steps as written are kept: GEN off, they play as before. ---- */
static uint32_t idm_gen_len(const track_t *s)
{
    return s->gen_len ? (uint32_t)clamp(s->gen_len, 2, 16) : 8u;
}
static int idm_chop_keys(uint32_t held)   /* (0.30) CHOP: the GEN page's keys held now (0: none, or the page left); 1: changed */
{
    static uint32_t was;
    uint32_t lo = 0, hi = 0, n = 0, i;
    if (held == was)
        return 0;
    was = held;
    for (i = 0; i < 16u; i++)
        if (held >> i & 1u) {
            if (!n)
                lo = i;
            hi = i;
            n++;
        }
    chop_a = (uint8_t)lo;
    chop_b = (uint8_t)hi;
    chop_mode = (uint8_t)(n == 0u ? 0u : n == 1u ? 1u : 2u);
    chop_seq++;
    return 1;
}
static uint32_t idm_chop_src(uint32_t t, uint32_t c)   /* CHOP: the step played c steps after the keys went down */
{
    uint32_t n = trk_steps[t] ? trk_steps[t] : 16u, lo = (chop_a * n + 8u) / 16u % n, hi = (chop_b * n + 8u) / 16u % n, len;
    if (chop_mode == 1u)
        return (lo + c) % n;
    if (hi < lo)
        hi = lo;
    len = hi - lo + 1u;
    return (lo + c % len) % n;
}
/* (0.31) EVOLVE: GEN's LOCK and RANGE as played, an LFO's on them or not (an LFO slow on LOCK: GEN loosens and
 * settles by itself; on RANGE: it thins out and fills in) */
static int32_t idm_gen_lock(uint32_t t)
{
    return clamp((int32_t)set.trk[t].gen_lock + idm_round(lfo_mod[t][LD_GLOCK] * 127.0f), 0, 127);
}
static int32_t idm_gen_rng(uint32_t t)
{
    return clamp((int32_t)set.trk[t].gen_range + idm_round(lfo_mod[t][LD_GRANGE] * 127.0f), 0, 127);
}
static uint32_t idm_order_src(int32_t rng, uint32_t base, uint32_t v, uint32_t n)   /* GEN on ORDER: v moves it */
{
    int32_t off = ((int32_t)v - 128) * rng * (int32_t)n / (127 * 256);
    return (uint32_t)(((int32_t)base + off) % (int32_t)n + (int32_t)n) % n;   /* (RANGE 127: anywhere in the ring) */
}
static uint32_t idm_gen_tick(uint32_t t, uint32_t k)
{
    const track_t *s = &set.trk[t];
    uint32_t len = idm_gen_len(s), mask = (1u << len) - 1u, r = gen_reg[t] & mask, top, v;
    int32_t lock = idm_gen_lock(t);
    top = r >> (len - 1u) & 1u;
    r = ((r << 1) | top) & mask;
    if ((idm_rand() & 0xFFFFu) < (uint32_t)(127 - lock) * 258u)   /* (0 .. half the time) */
        r ^= 1u;
    if (!r)                              /* (never all zeros: it would stay there) */
        r = 1u << (idm_rand() % len);
    gen_reg[t] = (uint16_t)((gen_reg[t] & ~mask) | r);
    v = r * 255u / mask;
    gen_v[t][k % MAXSTEPS] = (uint8_t)v;
    return v;
}
static void idm_fire(uint32_t t, uint32_t k, float x, int32_t loop);
static int idm_step_pass(uint32_t t, uint32_t k, float x, int32_t loop)   /* the ring at step k: GEN, then the hit */
{
    const track_t *s = &set.trk[t];
    uint32_t m = k, n = trk_steps[t] ? trk_steps[t] : 16u;
    if (chop_mode)                       /* (0.30) CHOP: the step the keys put here */
        m = idm_chop_src(t, ++chop_cnt[t]);
    if (s->gen_dest) {
        uint32_t v = idm_gen_tick(t, k);
        if (s->gen_dest == GD_HITS) {    /* HITS: the register's value under RANGE (doubled) plays */
            int32_t rg = idm_gen_rng(t);
            int play = v < (uint32_t)rg * 2u + 1u && rg;
            gen_play[t] = (uint16_t)(play ? gen_play[t] | 1u << k : gen_play[t] & ~(1u << k));
            if (play)
                idm_fire(t, m, x, loop);
            return play;
        }
        if (s->gen_dest == GD_ORDER)     /* (0.30) ORDER: GEN picks the step that plays here */
            m = idm_order_src(idm_gen_rng(t), m, v, n);
    }
    if (!(trk_hitsreal[t] >> m & 1u))
        return 0;
    idm_fire(t, m, x, loop);
    return 1;
}
static int32_t idm_gen_semis(int32_t rng, uint32_t v)   /* GEN on PITCH: a degree of the minor pentatonic */
{
    static const int8_t PENT[5] = {0, 3, 5, 7, 10};
    int32_t n = rng * 10 / 127, d = (int32_t)v * (n + 1) / 256 - n / 2, o = d >= 0 ? d / 5 : (d - 4) / 5;
    return o * 12 + PENT[d - o * 5];
}

/* (0.28) GEN, printed: the live pattern copied to slot to, each track that GEN drives with what GEN played it last
 * time round written into its steps (HITS: the steps it played; PITCH, VOL: each step's own; SOUND: each step's own
 * sound; a knob or one of the sixteen: each step's own value, while a step has room), and GEN off there (its LOCK,
 * LENGTH and RANGE kept, to turn on again). A variation to put in the song; on its own slot, GEN made permanent. */
static uint32_t idm_gen_print(uint32_t to)
{
    track_t *v;
    uint32_t t, k, q, n_gen = 0;
    to %= NPAT;
    v = pat[to];                         /* (written in its slot, no copy on the side: RAM is short) */
    for (t = 0; t < NTRACK; t++) {
        track_t *s = &v[t];
        uint32_t gd, n;
        *s = set.trk[t];
        gd = s->gen_dest;
        if (!gd)
            continue;
        n_gen++;
        n = (uint32_t)clamp(s->steps, 1, MAXSTEPS);
        if (gd == GD_HITS)
            s->hits = (uint16_t)(gen_play[t] & idm_mask(n));
        if (gd == GD_ORDER) {            /* (0.30) ORDER: the steps written again in the order GEN played them */
            static track_t o;
            o = *s;
            s->hits = 0;
            for (k = 0; k < n; k++) {
                uint32_t m = idm_order_src(idm_gen_rng(t), k, gen_v[t][k], n);
                s->hits |= (uint16_t)((o.hits >> m & 1u) << k);
                memcpy(s->st[k], o.st[m], sizeof s->st[k]);
                memcpy(s->sknob[k], o.sknob[m], sizeof s->sknob[k]);
                memcpy(s->sfx[k], o.sfx[m], sizeof s->sfx[k]);
                memcpy(s->slp[k], o.slp[m], sizeof s->slp[k]);
                s->lock[k] = o.lock[m];
            }
        }
        for (k = 0; k < n; k++) {
            uint32_t gv = gen_v[t][k];
            if (gd == GD_PITCH) {
                int32_t pz = idm_sf(s, k, SF_PITCH) + idm_gen_semis(idm_gen_rng(t), gv);
                s->st[k][SF_PITCH] = (uint8_t)(64 + clamp(pz, -24, 24));
            } else if (gd == GD_VOL) {
                float vol = (float)idm_sf(s, k, SF_VOL) * (1.0f - (float)idm_gen_rng(t) / 127.0f * (float)gv / 255.0f);
                s->st[k][SF_VOL] = (uint8_t)clamp((int32_t)(vol + 0.5f), 0, 127);
            } else if (gd == GD_SOUND && !s->lock[k]) {
                uint32_t span = 1u + (uint32_t)idm_gen_rng(t) * 7u / 127u, base = s->sound / FAMSIZE * FAMSIZE;
                uint32_t snd = base + (s->sound % FAMSIZE + gv * span / 256u) % FAMSIZE;
                if (snd != s->sound && snd < NSOUND) {
                    s->lock[k] = (uint8_t)(snd + 1u);
                    for (q = 0; q < 4u; q++)
                        s->sknob[k][q] = KNOB_FREE;
                }
            } else if (gd >= GD_P1 && gd < GD_P1 + 16u && !s->lock[k]) {
                int32_t d = ((int32_t)gv - 128) * idm_gen_rng(t) / 128;
                if (idm_eng(s)) {
                    uint32_t pp = (gd - GD_P1) & 15u;
                    idm_lock_set(s, k, pp, (uint32_t)clamp((int32_t)idm_ep_at(s, k, pp) + d, 0, 127));
                } else {
                    uint32_t kq = (gd - GD_P1) & 3u, at = s->sknob[k][kq] != KNOB_FREE ? s->sknob[k][kq] : s->knob[kq];
                    s->sknob[k][kq] = (uint8_t)clamp((int32_t)at + d, 0, 127);
                }
            }
        }
        s->gen_dest = GD_OFF;
    }
    if (to == set.pat) {                 /* (its own slot: the live tracks become the print) */
        for (t = 0; t < NTRACK; t++) {
            v[t].level = set.trk[t].level;
            v[t].mute = set.trk[t].mute;
            v[t].solo = set.trk[t].solo;
            set.trk[t] = v[t];
        }
    }
    set_dirty = 1;
    return n_gen;
}

static void idm_fire(uint32_t t, uint32_t k, float x, int32_t loop)
{
    track_t *s = &set.trk[t];
    float vel;
    uint32_t chance = idm_mod7(idm_sf(s, k, SF_CHANCE), lfo_mod[t][LD_CHANCE], 127.0f, 0, 127), n, trg;
    int go = idm_cond(t, (uint32_t)idm_sf(s, k, SF_COND), loop)
             && !(chance < 127u && (idm_rand() & 127u) >= chance) && !(set.density < 127u && (idm_rand() & 127u) >= set.density);
    cpu_hits++;                          /* (0.34: the CPU page counts them) */
    trk_prev[t] = (uint8_t)go;           /* CONDITION, CHANCE and DENSITY: 127 always plays */
    if (!go)
        return;
    trk_hits[t]++;
    trk_pulse[t] = 1.0f;
    trk_last[t] = (int8_t)k;
    idm_lfo_retrig(t);
    trg = (uint32_t)idm_sf(s, k, SF_TRIG);
    if (trg > NTRACK && trg - 1u - NTRACK != t)   /* (0.33) CUT: that track's voices out, the moment this one hits */
        bank_cut(trg - 1u - NTRACK);
    else if (trg && trg <= NTRACK && trg - 1u != t && idm_audible(trg - 1u)) {   /* TRIGGER: that track's sound too, as it is set */
        const track_t *o = &set.trk[trg - 1u];
        idm_hit_trk(trg - 1u, o, MAXSTEPS, o->sound, (int32_t)o->note + (int32_t)set.tune - 12, 0.78f * (float)o->level / 127.0f, o->knob);
        env_trig[trg - 1u] = 1;
        trk_pulse[trg - 1u] = 1.0f;
    }
    hit_fx[t][0] = s->sfx[k % MAXSTEPS][0];   /* its step's own FX, or the track's (0), until the next hit */
    hit_fx[t][1] = s->sfx[k % MAXSTEPS][1];
    hit_fx[t][2] = s->sfx[k % MAXSTEPS][2];
    hit_fx[t][3] = s->sfx[k % MAXSTEPS][3];
    if (!idm_audible(t))
        return;
    if (set.ch_out) {                    /* MIDI notes out: C2 (36) .. G2 for T1 .. T8, 15 ms long */
        if (note_off_in[t])
            idm_midi_note(0, set.ch_out, 36u + t, 0);
        idm_midi_note(1, set.ch_out, 36u + t, (uint32_t)clamp(idm_sf(s, k, SF_VOL), 1, 127));
        note_off_in[t] = 20;
    }
    vel = (k == 0u ? 1.0f : 0.78f) * (float)idm_sf(s, k, SF_VOL) / 127.0f * fm_clampf(1.0f + lfo_mod[t][LD_VOL], 0.0f, 2.0f);
    n = (uint32_t)idm_sf(s, k, SF_RATCHET);
    {
        ratchet_t *r = &trk_rat[t];
        uint32_t snd = idm_step_knobs(s, k, r->kn), q, gv = gen_v[t][k % MAXSTEPS], gd = s->gen_dest;
        int32_t note;
        if (gd == GD_SOUND && !s->lock[k % MAXSTEPS]) {   /* (0.27) GEN: another of the family's, RANGE how many */
            uint32_t span = 1u + (uint32_t)idm_gen_rng(t) * 7u / 127u, base = s->sound / FAMSIZE * FAMSIZE;
            uint32_t to = base + (s->sound % FAMSIZE + gv * span / 256u) % FAMSIZE;
            if (to != s->sound && to < NSOUND) {
                snd = to;
                for (q = 0; q < 4u; q++)
                    r->kn[q] = SOUND[snd].knob[q];
            }
        }
        note = idm_step_note(s, k, snd) + (int32_t)set.tune - 12
               + (int32_t)(lfo_mod[t][LD_PITCH] * 12.0f + (lfo_mod[t][LD_PITCH] >= 0.0f ? 0.5f : -0.5f));
        if (gd == GD_PITCH)
            note += idm_gen_semis(idm_gen_rng(t), gv);
        if (gd == GD_VOL)
            vel *= 1.0f - (float)idm_gen_rng(t) / 127.0f * (float)gv / 255.0f;
        for (q = 0; q < 4u; q++)         /* the LFOs on the sound's knobs */
            r->kn[q] = idm_mod7(r->kn[q], lfo_mod[t][LD_K1 + q], 64.0f, 0, 127);
        if (gd >= GD_P1 && gd < GD_P1 + 4u && !idm_eng(s))   /* GEN on a knob */
            r->kn[gd - GD_P1] = (uint8_t)clamp((int32_t)r->kn[gd - GD_P1] + ((int32_t)gv - 128) * idm_gen_rng(t) / 128, 0, 127);
        r->r = ((float)idm_sf(s, k, SF_RAMP) - 64.0f) / 64.0f;
        r->isep = (uint8_t)(idm_eng(s) && snd == s->sound);
        if (r->isep) {                   /* (0.21) its own sixteen: the step's, the LFOs' */
            idm_ep_play(t, s, k, r->ep);
            if (gd >= GD_P1 && gd < GD_P1 + 16u)   /* (0.27) GEN on one of them */
                r->ep[gd - GD_P1] = (uint8_t)clamp((int32_t)r->ep[gd - GD_P1] + ((int32_t)gv - 128) * idm_gen_rng(t) / 128, 0, 127);
            bank_hit_ep(t, snd, note, vel * idm_ramp(r->r, 0, n), r->ep);
        } else
            bank_hit(t, snd, note, vel * idm_ramp(r->r, 0, n), r->kn);
        env_trig[t] = 1;
        r->left = 0;
        if (n > 1u) {                    /* RATCHET: the rest of the step's n hits, spaced through it */
            r->n = (uint8_t)n;
            r->left = (uint8_t)(n - 1u);
            r->iv = 1.0f / (float)(trk_steps[t] * n);
            r->at = x + r->iv;
            r->snd = (uint16_t)snd;
            r->note = (int16_t)note;
            r->vel = vel;
        }
    }
}

static void idm_ratchets(uint32_t t, float a, float z, int wrapped)   /* a ratchet's repeats that crossed now */
{
    ratchet_t *r = &trk_rat[t];
    while (r->left) {
        float at = r->at - fm_floorf(r->at);
        if (!(wrapped ? (at > a || at <= z) : (at > a && at <= z)))
            break;
        if (r->isep)
            bank_hit_ep(t, r->snd, r->note, r->vel * idm_ramp(r->r, (uint32_t)(r->n - r->left), r->n), r->ep);
        else
            bank_hit(t, r->snd, r->note, r->vel * idm_ramp(r->r, (uint32_t)(r->n - r->left), r->n), r->kn);
        env_trig[t] = 1;
        trk_pulse[t] = 1.0f;
        r->at += r->iv;
        r->left--;
    }
}

/* ---------------------------------------------------------------- the chain --- */
static void idm_chain_insert(uint32_t at, uint32_t p, uint32_t reps)   /* an entry at at, the rest moved along */
{
    uint32_t i;
    if (set.song_len >= NCHAIN || at > set.song_len)
        return;
    for (i = set.song_len; i > at; i--) {
        set.chain_pat[i] = set.chain_pat[i - 1u];
        set.chain_rep[i] = set.chain_rep[i - 1u];
    }
    set.chain_pat[at] = (uint8_t)p;
    set.chain_rep[at] = (uint8_t)reps;
    set.song_len++;
}

static void idm_chain_delete(uint32_t at)   /* the entry at at taken out, the rest moved back */
{
    uint32_t i;
    if (at >= set.song_len)
        return;
    for (i = at; i + 1u < set.song_len; i++) {
        set.chain_pat[i] = set.chain_pat[i + 1u];
        set.chain_rep[i] = set.chain_rep[i + 1u];
    }
    set.song_len--;
    set.chain_rep[set.song_len] = 1;
    if (song_pos >= set.song_len)
        song_pos = 0;
    if (!set.song_len)
        set.song_on = 0;
}

/* ---------------------------------------------------------------- patterns --- */
/* pattern n becomes the live tracks: the playing one stored into its slot first; the mixer (level, mute, solo) kept.
 * The audio interrupt calls it at a bar's end; the main loop when the clock is stopped. */
static void idm_load_pattern(uint32_t n)
{
    uint32_t t;
    n %= NPAT;
    for (t = 0; t < NTRACK; t++) {
        track_t *s = &set.trk[t], in;
        pat[set.pat][t] = *s;            /* (0.37.2) stored before n is read: n the playing one keeps its edits */
        in = pat[n][t];
        in.level = s->level;
        in.mute = s->mute;
        in.solo = s->solo;
        *s = in;
    }
    set.pat = (uint8_t)n;
}

static void idm_copy_pattern(uint32_t to)   /* the live tracks copied into slot to (the playing one stays) */
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++)
        pat[to % NPAT][t] = set.trk[t];
}

/* ---- (0.25) PUNCH, sequenced: a pattern's lane (in its T1, a bar, looping) and the song's track (its first
 * SPK_BARS bars, from the chain's start), each a 16th the PUNCHes on there, any at once ---- */
#define SPK_BARS 96u
static uint16_t spk[SPK_BARS * 16u];     /* the song's PUNCH track */
static uint8_t spk_dirty;                /* (changed since saved) */
static uint32_t idm_lane_mask(const track_t *l, uint32_t pos)
{
    uint32_t i, m = 0, b = pos >> 3 & 1u, sh = pos & 7u;
    for (i = 0; i < NPK; i++)
        m |= (uint32_t)(l->pkb[2u * i + b] >> sh & 1u) << i;
    return m;
}
static void idm_lane_put(track_t *l, uint32_t pos, uint32_t m, int on)   /* PUNCHes m at step pos: on, or off */
{
    uint32_t i, b = pos >> 3 & 1u, sh = pos & 7u;
    for (i = 0; i < NPK; i++)
        if (m >> i & 1u)
            l->pkb[2u * i + b] = (uint8_t)(on ? l->pkb[2u * i + b] | 1u << sh : l->pkb[2u * i + b] & ~(1u << sh));
}
static void idm_lane_fix(track_t *l)     /* (a 0.24 lane: into bits) */
{
    uint32_t k, j;
    for (k = 0; k < 16u; k++) {
        if (l->pks[k] && l->pks[k] <= NPK)
            for (j = 0; j < (l->pkl[k] ? l->pkl[k] : 1u) && j < 16u; j++)
                idm_lane_put(l, (k + j) & 15u, 1u << (l->pks[k] - 1u), 1);
        l->pks[k] = l->pkl[k] = 0;
    }
}
static int32_t idm_song16(float frac)    /* the song's 16th now (-1: not in song mode, or past its track) */
{
    uint32_t i, bar = song_rep;
    if (!set.song_on || !set.song_len || !song_started)
        return -1;
    for (i = 0; i < song_pos && i < set.song_len; i++)
        bar += set.chain_rep[i];
    return bar < SPK_BARS ? (int32_t)(bar * 16u + ((uint32_t)(frac * 16.0f) & 15u)) : -1;
}

/* a bar's end (audio interrupt): the song moves on, or a queued pattern comes in */
static void idm_bar_turn(void)
{
    uint8_t was = set.pat;
    if (set.song_on && set.song_len) {
        if (!song_started) {
            song_started = 1;
            song_pos = song_from < set.song_len ? song_from : 0u;
            song_rep = 0;
        } else if (++song_rep >= set.chain_rep[song_pos]) {
            song_rep = 0;
            song_pos = (uint8_t)((song_pos + 1u) % set.song_len);
        }
        if (set.chain_pat[song_pos] != set.pat)
            idm_load_pattern(set.chain_pat[song_pos]);
        pat_next = -1;
    } else if (pat_next >= 0) {
        idm_load_pattern((uint32_t)pat_next);
        pat_next = -1;
    }
    cpu_bar = (uint8_t)(set.pat != was ? 2u : 1u);   /* (0.34: the CPU page's worst moment says so) */
}

static uint32_t idm_sum(const void *p, uint32_t n)   /* FNV-1a: has this half changed since it was saved */
{
    const uint8_t *b = (const uint8_t *)p;
    uint32_t h = 2166136261u;
    while (n--)
        h = (h ^ *b++) * 16777619u;
    return h;
}

static volatile uint8_t backup_hold;     /* (0.34) a backup streaming: no saving meanwhile */
static int idm_save_all(void)            /* SAVE: the settings, and each bank of patterns that changed */
{
    uint32_t i, sz = sizeof pat / NBANK;
    int r;
    if (backup_hold)
        return 1;
    for (i = 0; i < NTRACK; i++) {
        pat[set.pat][i] = set.trk[i];
        set.mix_level[i] = set.trk[i].level;
        set.mix_mute[i] = set.trk[i].mute;
        set.mix_solo[i] = set.trk[i].solo;
    }
    r = plat_store_save(OBJ_SETTINGS, &set, SET_SAVED);
    if (r == 0 && spk_dirty) {           /* (0.25) the song's PUNCH track, changed */
        r = plat_store_save(OBJ_SPK, spk, sizeof spk);
        if (r == 0)
            spk_dirty = 0;
    }
    for (i = 0; i < NBANK && r == 0; i++) {
        const uint8_t *bank = (const uint8_t *)pat + i * sz;
        uint32_t h = idm_sum(bank, sz);
        if (h != pat_saved[i]) {
            r = plat_store_save(BANK_OBJ(i), bank, sz);
            if (r == 0)
                pat_saved[i] = h;
        }
    }
    return r;
}

static int32_t idm_loop(uint32_t t, uint32_t bar, float frac)   /* which turn of its ring, since PLAY (from 0) */
{
    float turns = ((float)SPEED_P[trk_speed[t]] * ((float)bar - 1.0f + frac)) / (float)SPEED_Q[trk_speed[t]];
    return turns < 0.0f ? -1 : (int32_t)turns;
}

static float step_x[NTRACK][MAXSTEPS];   /* where each step sits in its turn, worked out once a block (app_render) */
static float step_last[NTRACK] = {-1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f, -1.0f};   /* the last hit's place */

static void idm_clock_chunk(uint32_t n)  /* audio interrupt: n samples on; fire every hit that crossed the gate */
{
    float spb = SR * 240.0f / (ext_bpm > 0.0f ? ext_bpm * ext_trim : (float)set.bpm), f0 = bar_frac, f1 = bar_frac + (float)n / spb, m0, m1;
    uint32_t b0 = bar_n, b1 = bar_n, t, k;
    if (f1 >= 1.0f) {
        f1 -= 1.0f;
        b1++;
        idm_bar_turn();                  /* the song, or a queued pattern: before this chunk's hits */
    }
    if (set.clk_out == 1u) {             /* MIDI clock out: 24 a beat, 96 a bar, by the straight time */
        uint32_t t0 = (uint32_t)(f0 * 96.0f), t1 = (uint32_t)((b1 != b0 ? f1 + 1.0f : f1) * 96.0f);
        while (t0 < t1) {
            idm_midi_rt(0xF8u);
            t0++;
        }
    }
    for (t = 0; t < NTRACK; t++)         /* MIDI notes out: each owed note-off, when it's due */
        if (note_off_in[t] && !--note_off_in[t] && set.ch_out)
            idm_midi_note(0, set.ch_out, 36u + t, 0);
    m0 = idm_swung(f0);
    m1 = idm_swung(f1);
    for (t = 0; t < NTRACK; t++) {
        track_t *s = &set.trk[t];
        float a = idm_ring_phase(t, b0, m0), z;
        int wrapped;
        int32_t loop;
        if (!idm_lfo_on(t, LD_SPEED))
            trk_speed[t] = s->speed;
        else if (b1 != b0) {             /* SPEED under an LFO: at a bar line where the new speed's turn starts */
            uint32_t sp = idm_speed_to(t);
            if (b1 % SPEED_Q[sp] == 0u)
                trk_speed[t] = (uint8_t)sp;
        }
        {                                /* STEPS, an LFO's on it or not: at once, the ring's turn going on */
            uint32_t want = idm_lfo_on(t, LD_STEPS) ? idm_steps_to(t) : s->steps;
            if (trk_steps[t] != want) {
                trk_steps[t] = (uint8_t)want;
                idm_hits_live(t);
                for (k = 0; k < want; k++)
                    step_x[t][k] = idm_step_at(t, k);
                if (a < step_last[t] + 0.5f / (float)want)
                    a = step_last[t] + 0.5f / (float)want;   /* (a hit just played: not again where the grid moved it) */
            }
        }
        z = idm_ring_phase(t, b1, m1);
        wrapped = z < a;
        loop = idm_loop(t, b1, m1);      /* the turn z is in (bar 1 starts the first) */
        if (chop_seen[t] != chop_seq) {  /* (0.30) CHOP: new keys, their first step played now */
            chop_seen[t] = chop_seq;
            chop_cnt[t] = 0;
            if (chop_mode) {
                uint32_t m0 = idm_chop_src(t, 0);
                idm_hits_live(t);
                if (trk_hitsreal[t] >> m0 & 1u)
                    idm_fire(t, m0, a < 0.0f ? 0.0f : a, loop);
            }
        }
        idm_ratchets(t, a, z, wrapped);
        idm_hits_live(t);
        if (wrapped) {                   /* the old turn's last hits, then the new turn */
            for (k = 0; k < trk_steps[t]; k++)
                if ((trk_visit[t] >> k & 1u) && step_x[t][k] > a)
                    idm_step_pass(t, k, step_x[t][k], loop - 1);
            if (s->arot != 4u && s->hits)   /* a full turn: AUTO-ROTATE turns the pattern */
                idm_turn_trk(s, (int32_t)s->arot - 4);
            step_last[t] = -1.0f;
            idm_hits_live(t);
            for (k = 0; k < trk_steps[t]; k++)
                if (trk_visit[t] >> k & 1u)
                    step_x[t][k] = idm_step_at(t, k);
            a = -1.0f;
        }
        for (k = 0; k < trk_steps[t]; k++) {
            float x;
            if (!(trk_visit[t] >> k & 1u))
                continue;
            x = step_x[t][k];
            if (x > a && x <= z) {
                if (idm_step_pass(t, k, x, loop))
                    step_last[t] = x;
            }
        }
        trk_phase[t] = z;
    }
    bar_frac = f1;
    if (b1 != bar_n) {
        bar_n = b1;
        bars_seen++;
    }
    {                                    /* PUNCH sequenced: the pattern's lane and the song's track, here */
        int32_t s16 = idm_song16(f1);
        uint32_t m = idm_lane_mask(&set.trk[0], (uint32_t)(f1 * 16.0f) & 15u) | (s16 >= 0 ? spk[s16] : 0u);
        punch_seq = m & ~pk_erase;       /* (REC, SEL held: what it passes erased, not played) */
        punch_held = punch_ui | punch_midi | punch_seq;
    }
}

/* ------------------------------------------------------------------ the sound --- */
static float buf_l[APP_BLOCK], buf_r[APP_BLOCK];
static volatile float out_peak[2];       /* the output's level (AUDIO's meter), falling */
static float gain_now;
static svf_t master_f[2];

/* a track's bus, between its voices and the mix: ENV's envelope, drive, filter and EQ, each skipped while plain */
static float tb_l[DSP_NBUS][CHUNK], tb_r[DSP_NBUS][CHUNK];
typedef struct {
    float env, rise, k;
    uint32_t hold;
    uint8_t stage;                       /* 0 off (silent), 1 attack, 2 hold, 3 decay, 4 open (no decay) */
    svf_t f[2], mid[2];
    float lo[2], hi[2];                  /* the EQ's shelves: one-pole low-passes */
    float pan, wid;                      /* PAN, WIDTH as the last chunk ended them, -1..1 (0: centre, as it is) */
    float chold[2], hph;                 /* CRUSH's rate: the sample held, how far to the next */
    uint32_t idle;                       /* chunks since its bus last had sound (long enough: the chain sleeps) */
} chain_t;
static chain_t chain[NTRACK];
#define SHELF_LO 0.0169f                 /* the EQ's shelves, one-pole: 120 Hz, 6 kHz */
#define SHELF_HI 0.575f

static float idm_env_secs_a(uint32_t v) { float u = (float)v / 127.0f; return 0.5f * u * u; }
static float idm_env_secs_h(uint32_t v) { float u = (float)v / 127.0f; return 2.0f * u * u; }
static float idm_env_secs_d(uint32_t v) { return 0.005f * fm_exp2f((float)v / 127.0f * 9.6f); }
static float idm_cut_hz_v(int32_t cut, int32_t envf, float env)   /* the filter's cutoff, the envelope opening it */
{
    return fm_minf(30.0f * fm_exp2f((float)cut / 127.0f * 9.3f + (float)envf / 64.0f * 6.0f * env), 16000.0f);
}
static float idm_cut_hz(const track_t *s, float env) { return idm_cut_hz_v(s->f_cut, s->env_f, env); }

typedef struct {                         /* a track's ENV values as the chain plays them: the LFOs on them */
    int32_t env_a, env_h, env_d, env_f, f_type, f_cut, f_res, f_drive, eq_lo, eq_mid, eq_hi, eq_freq, pan, width, snd_d, snd_r, bits, rate;
} chainv_t;
static chainv_t idm_chainv(uint32_t t)
{
    const track_t *s = &set.trk[t];
    const volatile float *m = lfo_mod[t];
    chainv_t v;
    v.env_a = idm_mod7(s->env_a, m[LD_ATTACK], 64.0f, 0, 127);
    v.env_h = s->env_h;
    v.env_d = s->env_d ? idm_mod7(s->env_d, m[LD_DECAY], 64.0f, 1, 127) : 0;
    v.env_f = clamp(s->env_f + (int32_t)(m[LD_ENVF] * 64.0f), -64, 63);
    v.f_type = s->f_type;
    v.f_cut = idm_mod7(s->f_cut, m[LD_CUT], 64.0f, 0, 127);
    v.f_res = idm_mod7(s->f_res, m[LD_RES], 64.0f, 0, 127);
    v.f_drive = idm_mod7(s->f_drive, m[LD_DRIVE], 64.0f, 0, 127);
    v.eq_lo = clamp(s->eq_lo + (int32_t)(m[LD_EQLO] * 63.0f), -63, 63);
    v.eq_mid = clamp(s->eq_mid + (int32_t)(m[LD_EQMID] * 63.0f), -63, 63);
    v.eq_hi = clamp(s->eq_hi + (int32_t)(m[LD_EQHI] * 63.0f), -63, 63);
    v.eq_freq = clamp(s->eq_freq + (int32_t)(m[LD_EQFREQ] * 64.0f), -64, 63);
    {                                    /* the last hit's own FX in place of the track's (0.14) */
        const volatile uint8_t *h = hit_fx[t];
        v.pan = clamp((h[XF_PAN] ? (int32_t)h[XF_PAN] - 65 : s->pan) + (int32_t)(m[LD_PAN] * 64.0f), -64, 63);
        v.snd_d = idm_mod7(h[XF_DLY] ? (int32_t)h[XF_DLY] - 1 : s->snd_dly, m[LD_DLY], 127.0f, 0, 127);
        v.snd_r = idm_mod7(h[XF_REV] ? (int32_t)h[XF_REV] - 1 : s->snd_rev, m[LD_REV], 127.0f, 0, 127);
        v.bits = idm_mod7(h[XF_BITS] ? (int32_t)h[XF_BITS] - 1 : s->crush_bits, m[LD_BITS], 127.0f, 0, 127);
    }
    v.width = clamp(s->width + (int32_t)(m[LD_WIDTH] * 64.0f), -64, 63);
    v.rate = idm_mod7(s->crush_rate, m[LD_RATE], 127.0f, 0, 127);
    return v;
}
static float idm_eq_gain(int32_t v) { return fm_exp2f((float)v / 63.0f * 1.993f); }   /* -63..63: -12..+12 dB */

static void idm_chain(uint32_t t, float *ol, float *or, float *sd, float *sr, uint32_t n)   /* track t's bus, through its chain, into the mix (and the FX bus) */
{
    const chainv_t sv = idm_chainv(t), *s = &sv;   /* (its values with the LFOs on them) */
    chain_t *c = &chain[t];
    float *l = tb_l[t], *r = tb_r[t];
    int env_on = s->env_a || s->env_d, quiet = 1, fx = s->f_type || s->f_drive || s->eq_lo || s->eq_mid || s->eq_hi;
    uint32_t i, ch;
    for (i = 0; i < n && quiet; i++)     /* nothing on the bus, nothing left ringing: the chain sleeps */
        quiet = l[i] == 0.0f && r[i] == 0.0f;
    if (quiet && !env_trig[t]) {
        if (!fx || c->idle > 300u) {     /* (300 chunks: 0.2 s of a filter's or a shelf's tail) */
            if (fx && c->idle == 301u) {
                memset(c->f, 0, sizeof c->f);
                memset(c->mid, 0, sizeof c->mid);
                c->lo[0] = c->lo[1] = c->hi[0] = c->hi[1] = 0.0f;
            }
            if (c->idle < 400u)
                c->idle++;
            return;
        }
        c->idle++;
    } else
        c->idle = 0;
    if (env_trig[t]) {                   /* a hit: the envelope from the start */
        env_trig[t] = 0;
        if (env_on) {
            float a = idm_env_secs_a(s->env_a) * SR;
            c->stage = a >= 1.0f ? 1u : 2u;
            c->rise = a >= 1.0f ? 1.0f / a : 0.0f;
            c->env = a >= 1.0f ? 0.0f : 1.0f;
            c->hold = (uint32_t)(idm_env_secs_h(s->env_h) * SR);
            c->k = s->env_d ? fm_expf(-6.9f / (idm_env_secs_d(s->env_d) * SR)) : 1.0f;
        }
    }
    {                                    /* one pass: both sides together, every stage that's on, into the mix */
        float e[CHUNK], pre = 1.0f, post = 1.0f, k = 1.0f, glo = 0.0f, gmid = 0.0f, ghi = 0.0f, pk = 0.0f;
        svf_c_t fc = svf_coef(0.1f, 1.0f), mc = fc;
        float lo0 = c->lo[0], lo1 = c->lo[1], hi0 = c->hi[0], hi1 = c->hi[1];
        int drive = s->f_drive != 0, filt = s->f_type != 0, elo = s->eq_lo != 0, emid = s->eq_mid != 0, ehi = s->eq_hi != 0;
        uint32_t ft = s->f_type;
        float p0 = c->pan, w0 = c->wid, p1 = (float)s->pan / 64.0f, w1 = (float)s->width / 64.0f;
        float dp = (p1 - p0) / (float)n, dw = (w1 - w0) / (float)n;   /* (a chunk's glide: no zipper) */
        int field = p0 != 0.0f || p1 != 0.0f || w0 != 0.0f || w1 != 0.0f;
        int crush = s->bits || s->rate, send = s->snd_d || s->snd_r;
        float qs = 0.0f, qi = 0.0f, hstep = 1.0f;
        float gd = (float)s->snd_d * (float)s->snd_d / 16129.0f, gr = (float)s->snd_r * (float)s->snd_r / 16129.0f;
        if (s->bits) {                   /* CRUSH's bits: 16 down to 3 (as a float: an LFO sweeps it smoothly) */
            qs = fm_exp2f(15.0f - (float)s->bits / 127.0f * 13.0f);
            qi = 1.0f / qs;
        }
        if (s->rate)                     /* CRUSH's rate: 44 kHz down to about 1.4 */
            hstep = fm_exp2f(-(float)s->rate / 127.0f * 5.0f);
        if (send)
            fx_sent = 1;
        (void)ch;
        if (env_on)                      /* the envelope, a sample at a time */
            for (i = 0; i < n; i++) {
                switch (c->stage) {
                case 1:
                    c->env += c->rise;
                    if (c->env >= 1.0f) {
                        c->env = 1.0f;
                        c->stage = 2;
                    }
                    break;
                case 2:
                    if (c->hold)
                        c->hold--;
                    else
                        c->stage = s->env_d ? 3u : 4u;
                    break;
                case 3:
                    c->env *= c->k;
                    if (c->env < 0.00003f) {
                        c->env = 0.0f;
                        c->stage = 0;
                    }
                    break;
                case 4:
                    break;
                default:
                    c->env = 0.0f;
                    break;
                }
                e[i] = c->env;
            }
        if (drive) {
            pre = 1.0f + (float)s->f_drive / 127.0f * 6.0f;
            post = 1.0f / (1.0f + (float)s->f_drive / 127.0f * 2.0f);
        }
        if (filt) {
            k = 2.0f - 1.9f * (float)s->f_res / 127.0f;
            fc = svf_coef(svf_g(idm_cut_hz_v(s->f_cut, s->env_f, env_on ? c->env : 0.0f)), k);
        }
        if (elo || emid || ehi) {
            glo = idm_eq_gain(s->eq_lo) - 1.0f;
            gmid = (idm_eq_gain(s->eq_mid) - 1.0f) * 1.4f;
            ghi = idm_eq_gain(s->eq_hi) - 1.0f;
            if (emid)
                mc = svf_coef(svf_g(1000.0f * fm_exp2f((float)s->eq_freq / 64.0f * 2.32f)), 1.4f);
        }
        for (i = 0; i < n; i++) {
            float x0 = l[i], x1 = r[i];
            if (env_on) {
                x0 *= e[i];
                x1 *= e[i];
            }
            if (drive) {                 /* DRIVE: into a soft clip */
                x0 = fm_tanhf(x0 * pre) * post;
                x1 = fm_tanhf(x1 * pre) * post;
            }
            if (filt) {                  /* FILTER: LP, HP or BP, the envelope opening it */
                svf_out_t o0 = svf_tick(&c->f[0], x0, &fc), o1 = svf_tick(&c->f[1], x1, &fc);
                x0 = ft == 1u ? o0.lp : ft == 2u ? o0.hp : o0.bp * k;
                x1 = ft == 1u ? o1.lp : ft == 2u ? o1.hp : o1.bp * k;
            }
            if (elo) {                   /* EQ: a low shelf (one-pole), a bell, a high shelf (one-pole) */
                lo0 += (x0 - lo0) * SHELF_LO;
                lo1 += (x1 - lo1) * SHELF_LO;
                x0 += glo * lo0;
                x1 += glo * lo1;
            }
            if (emid) {
                x0 += gmid * svf_tick(&c->mid[0], x0, &mc).bp;
                x1 += gmid * svf_tick(&c->mid[1], x1, &mc).bp;
            }
            if (ehi) {
                hi0 += (x0 - hi0) * SHELF_HI;
                hi1 += (x1 - hi1) * SHELF_HI;
                x0 += ghi * (x0 - hi0);
                x1 += ghi * (x1 - hi1);
            }
            if (crush) {                 /* CRUSH: the rate (a sample held), then the bits */
                if (s->rate) {
                    c->hph += hstep;
                    if (c->hph >= 1.0f) {
                        c->hph -= 1.0f;
                        c->chold[0] = x0;
                        c->chold[1] = x1;
                    }
                    x0 = c->chold[0];
                    x1 = c->chold[1];
                }
                if (s->bits) {
                    x0 = fm_floorf(x0 * qs + 0.5f) * qi;
                    x1 = fm_floorf(x1 * qs + 0.5f) * qi;
                }
            }
            if (field) {                 /* WIDTH (mid and side), then PAN (a balance: the centre as it was) */
                float mid, side;
                p0 += dp;
                w0 += dw;
                mid = (x0 + x1) * 0.5f;
                side = (x0 - x1) * 0.5f * (1.0f + w0);
                x0 = (mid + side) * (p0 > 0.0f ? 1.0f - p0 : 1.0f);
                x1 = (mid - side) * (p0 < 0.0f ? 1.0f + p0 : 1.0f);
            }
            if (send) {                  /* the sends: after everything, mono */
                float mono = (x0 + x1) * 0.5f;
                sd[i] += mono * gd;
                sr[i] += mono * gr;
            }
            ol[i] += x0;
            or[i] += x1;
            x0 = fm_fabsf(x0) > fm_fabsf(x1) ? fm_fabsf(x0) : fm_fabsf(x1);
            pk = x0 > pk ? x0 : pk;
        }
        if (pk > trk_peak[t])
            trk_peak[t] = pk;
        c->lo[0] = lo0;
        c->lo[1] = lo1;
        c->hi[0] = hi0;
        c->hi[1] = hi1;
        c->pan = p1;
        c->wid = w1;
    }
}

/* (0.32) the CPU monitor (GLO's CPU page): each block's time, by who spent it, in % of the block's budget (5.8 ms).
 * cpu_avg: each track's (its voices, its chain), the FX bus's, the rest's, smoothed; cpu_spk: the worst block lately,
 * each track's share of it then (held 4 s, then the next worst takes its place) */
#define CPU_BUDGET ((float)APP_BLOCK / 44100.0f * 1e6f * (float)PLAT_TICKS_PER_US)
enum { CPU_FX = NTRACK, CPU_CLOCK, CPU_LFO, CPU_REST, NCPU };   /* (0.34: the clock and the LFOs apart from the mix) */
static float cpu_avg_v[NTRACK], cpu_avg_c[NTRACK], cpu_avg[NCPU], cpu_tot, cpu_spk[NCPU], cpu_spk_v[NTRACK], cpu_spk_tot;
static uint32_t cpu_spk_at, cpu_chain[NTRACK], cpu_fx, cpu_clock, cpu_lfo;
static uint16_t cpu_spk_hits, cpu_spk_voices;   /* (0.34) the worst block's hits, and its voices at its end */
static uint8_t cpu_spk_bar;
static void idm_cpu_block(uint32_t t0)   /* the block's end: its costs into the monitor */
{
    float tot = (float)(plat_ticks24() - t0) / CPU_BUDGET * 100.0f, sum = 0.0f, v[NCPU], vv[NTRACK];
    uint32_t t, now = plat_ms();
    for (t = 0; t < NTRACK; t++) {
        float c = (float)cpu_chain[t] / CPU_BUDGET * 100.0f;
        vv[t] = (float)dsp_cost[t] / CPU_BUDGET * 100.0f;
        v[t] = vv[t] + c;
        cpu_avg_v[t] += (vv[t] - cpu_avg_v[t]) * 0.02f;
        cpu_avg_c[t] += (c - cpu_avg_c[t]) * 0.02f;
        sum += v[t];
        dsp_cost[t] = 0;
        cpu_chain[t] = 0;
    }
    v[CPU_FX] = (float)cpu_fx / CPU_BUDGET * 100.0f;
    v[CPU_CLOCK] = (float)cpu_clock / CPU_BUDGET * 100.0f;
    v[CPU_LFO] = (float)cpu_lfo / CPU_BUDGET * 100.0f;
    v[CPU_REST] = fm_maxf(tot - sum - v[CPU_FX] - v[CPU_CLOCK] - v[CPU_LFO], 0.0f);
    for (t = 0; t < NCPU; t++)
        cpu_avg[t] += (v[t] - cpu_avg[t]) * 0.02f;
    cpu_tot += (tot - cpu_tot) * 0.02f;
#ifdef PLAT_HOST
    {                                    /* (the simulator: IDM_CPU_LOG, a line a block: who spent it, the voices each) */
        static FILE *lf;
        static int tried;
        if (!tried) {
            tried = 1;
            if (getenv("IDM_CPU_LOG") && *getenv("IDM_CPU_LOG"))
                lf = fopen(getenv("IDM_CPU_LOG"), "w");
        }
        if (lf && playing) {
            uint8_t nv[DSP_NBUS] = {0};
            bank_bus_count(nv);
            fprintf(lf, "%u %.2f %u %u", (unsigned)bar_n, bar_frac, (unsigned)cpu_hits, (unsigned)cpu_bar);
            for (t = 0; t < NTRACK; t++)
                fprintf(lf, " %.2f:%.2f:%u", vv[t], v[t] - vv[t], (unsigned)nv[t]);
            fprintf(lf, " %.2f %.2f %.2f %.2f\n", (float)cpu_fx / CPU_BUDGET * 100.0f, (float)cpu_clock / CPU_BUDGET * 100.0f,
                    (float)cpu_lfo / CPU_BUDGET * 100.0f, tot);
        }
    }
#endif
    if (tot > cpu_spk_tot || now - cpu_spk_at > 4000u) {   /* (the worst lately: its shares kept) */
        cpu_spk_tot = tot;
        cpu_spk_at = now;
        for (t = 0; t < NCPU; t++)
            cpu_spk[t] = v[t];
        for (t = 0; t < NTRACK; t++)
            cpu_spk_v[t] = vv[t];
        cpu_spk_hits = cpu_hits;
        cpu_spk_bar = cpu_bar;
        cpu_spk_voices = (uint16_t)bank_voices();
    }
    dsp_cost[DSP_NBUS] = 0;
    cpu_fx = cpu_clock = cpu_lfo = 0;
    cpu_hits = 0;
    cpu_bar = 0;
}

static float lim_g = 1.0f;               /* the master limiter's gain now */
static float idm_soft(float x)           /* straight to 0.8, then bending to 0.98 (only a limiter's slip gets there) */
{
    float a = fm_fabsf(x), y;
    if (a <= 0.8f)
        return x;
    y = 0.8f + 0.18f * fm_tanhf((a - 0.8f) / 0.18f);
    return x < 0.0f ? -y : y;
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i, c;
    float gain = (float)master_q12 / 4096.0f * 8300000.0f * (float)set.volume / 110.0f, g = 0.0f;
    int filt = set.cutoff < 127u;
    uint32_t cpu_t0 = plat_ticks24(), cpu_u;
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    for (i = 0; i < n; i++)
        buf_l[i] = buf_r[i] = fx_snd_d[i] = fx_snd_r[i] = 0.0f;
    fx_sent = 0;
    if (playing) {                       /* the steps' places: the same all block */
        uint32_t t, k;
        for (t = 0; t < NTRACK; t++)
            for (k = 0; k < trk_steps[t]; k++)
                if (trk_visit[t] >> k & 1u)
                    step_x[t][k] = idm_step_at(t, k);
    }
    for (c = 0; c < n; c += CHUNK) {     /* the clock and the voices, a chunk at a time: hits land within 0.7 ms */
        uint32_t m = n - c < CHUNK ? n - c : CHUNK, b, j;
        cpu_u = plat_ticks24();
        for (b = 0; b < NTRACK; b++) {   /* the LFOs, once a chunk */
            if (set.trk[b].lfo[0].depth || set.trk[b].lfo[1].depth) {
                idm_lfo_step(b, 0, m);
                idm_lfo_step(b, 1, m);
            }
            idm_lfo_sum(b);
            if (!playing)
                idm_seq_idle(b);
        }
        cpu_lfo += plat_ticks24() - cpu_u;
        cpu_u = plat_ticks24();
        if (playing)
            idm_clock_chunk(m);
        cpu_clock += plat_ticks24() - cpu_u;
        for (b = 0; b < DSP_NBUS; b++) { /* each track's bus, then its chain into the mix */
            for (j = 0; j < m; j++)
                tb_l[b][j] = tb_r[b][j] = 0.0f;
            bus_l[b] = tb_l[b];
            bus_r[b] = tb_r[b];
        }
        bank_render(buf_l + c, buf_r + c, m);
        for (b = 0; b < NTRACK; b++) {
            cpu_u = plat_ticks24();
            idm_chain(b, buf_l + c, buf_r + c, fx_snd_d + c, fx_snd_r + c, m);
            cpu_chain[b] += plat_ticks24() - cpu_u;
        }
        for (j = 0; j < m; j++) {        /* (the bus with no track) */
            buf_l[c + j] += tb_l[NTRACK][j];
            buf_r[c + j] += tb_r[NTRACK][j];
        }
    }
    cpu_u = plat_ticks24();
    {                                    /* the FX bus: its returns into the mix */
        fx_par_t fp;
        float fr = FX_TIME_BARS[set.dly_time] * 240.0f / (float)set.bpm * FX_SR;
        while (fr > (float)(FX_DLY_MAX - 4u))   /* (too long at this tempo: half as long) */
            fr *= 0.5f;
        fp.dly_frames = fr;
        fp.fb = (float)set.dly_fb / 127.0f * 0.98f;
        fp.tone = 1.0f - fm_expf(-6.2832f * 400.0f * fm_exp2f((float)set.dly_tone / 127.0f * 4.8f) / FX_SR);
        fp.spread = (float)set.dly_spread / 127.0f;
        fp.size = 0.25f + 0.75f * (float)set.rev_size / 127.0f;
        fp.decay = 0.3f * fm_exp2f((float)set.rev_decay / 127.0f * 5.0f);
        fp.damp = 1.0f - fm_expf(-6.2832f * 11000.0f * fm_exp2f(-(float)set.rev_damp / 127.0f * 5.0f) / FX_SR);
        fp.d2r = (float)set.dly_rev / 127.0f;
        if (punch_held >> PK_THROW & 1u)  /* (THROW: the feedback up while held) */
            fp.fb = fm_maxf(fp.fb, (float)set.pk_throw / 127.0f * 0.98f);
        punch_pre(buf_l, buf_r, n);
        fx_render(buf_l, buf_r, n, &fp, fx_sent);
        {
            pk_par_t pp;
            pp.bar_frames = 240.0f / (float)set.bpm * SR;
            pp.bar_pos = playing ? bar_frac : -1.0f;
            pp.sweep = pp.bar_frames / SR * 0.25f * (float)(1u << (set.pk_sweep >> 5));   /* 1/4, 1/2, 1, 2 bars */
            pp.reso = 1.4f - (float)set.pk_reso / 127.0f * 1.25f;
            pp.crush = (float)set.pk_crush / 127.0f;
            pp.throw_fb = (float)set.pk_throw / 127.0f;
            punch_post(buf_l, buf_r, n, &pp);
        }
    }
    cpu_fx = plat_ticks24() - cpu_u;
    for (i = 0; i < NTRACK; i++) {
        trk_pulse[i] *= 0.93f;
        trk_peak[i] *= 0.975f;           /* (a meter's fall: about 38 dB a second) */
    }
    out_peak[0] *= 0.97f;
    out_peak[1] *= 0.97f;
    if (filt)
        g = svf_g(120.0f * fm_exp2f((float)set.cutoff / 127.0f * 7.4f));
    {                                    /* the master filter (ORBITS' FILTER), its coefficients once a block */
    svf_c_t mf = svf_coef(g, 1.1f);
    for (i = 0; i < n; i++) {
        float l = buf_l[i], r = buf_r[i];
        if (filt) {
            l = svf_tick(&master_f[0], l, &mf).lp;
            r = svf_tick(&master_f[1], r, &mf).lp;
        }
#ifdef PLAT_HOST
        {                                /* (the simulator: how hard the mix drives the master, for the tests) */
            extern float host_pre_pk, host_pre_over, host_post_over;
            float a = fm_fabsf(l) > fm_fabsf(r) ? fm_fabsf(l) : fm_fabsf(r);
            host_pre_pk = a > host_pre_pk ? a : host_pre_pk;
            host_pre_over += a * 1.6f > 0.9f ? 1.0f : 0.0f;
        }
#endif
        {                                /* the master (0.18): a little drive, a limiter, a soft clip for its slip */
            float a, k;
            l *= 1.25f;
            r *= 1.25f;
            a = fm_fabsf(l) > fm_fabsf(r) ? fm_fabsf(l) : fm_fabsf(r);
            k = a > 0.72f ? 0.72f / a : 1.0f;   /* (the gain that would keep it at 0.72) */
            lim_g += (k - lim_g) * (k < lim_g ? 0.35f : 0.00025f);   /* (down at once, back in ~90 ms) */
            l = idm_soft(l * lim_g);
            r = idm_soft(r * lim_g);
#ifdef PLAT_HOST
            {
                extern float host_post_over;
                host_post_over += fm_fabsf(l) > 0.8f || fm_fabsf(r) > 0.8f ? 1.0f : 0.0f;
            }
#endif
        }
        if (fm_fabsf(l) > out_peak[0])
            out_peak[0] = fm_fabsf(l);
        if (fm_fabsf(r) > out_peak[1])
            out_peak[1] = fm_fabsf(r);
        gain_now += (gain - gain_now) * 0.004f;
        lr[2 * i] = (int32_t)(l * gain_now);
        lr[2 * i + 1] = (int32_t)(r * gain_now);
    }
    }
    idm_cpu_block(cpu_t0);
}

void app_panic(void)
{
    playing = 0;
    bank_panic();
}

/* the song slots' buffer: one part of a song at a time (0.16; 0.10 .. 0.15 converted 0.8's and 0.9's saved data
 * here: their area is the songs' pool now) */
static uint8_t song_buf[PLAT_STORE_MAX] __attribute__((aligned(4))) PLAT_POOL;
static track_t def_trk[NTRACK] PLAT_POOL;

static void idm_live_from_pattern(void)  /* the live tracks: the pattern playing, with the mixer */
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++) {
        set.trk[t] = pat[set.pat][t];
        set.trk[t].level = set.mix_level[t];
        set.trk[t].mute = set.mix_mute[t];
        set.trk[t].solo = set.mix_solo[t];
    }
}

static void idm_init(void);
static void idm_ep_fix_all(void)         /* (0.21) every track on an engine of sixteen: its own, as from before */
{
    uint32_t i;
    for (i = 0; i < NPAT * NTRACK; i++)
        idm_ep_fix(&pat[i / NTRACK][i % NTRACK]);
    for (i = 0; i < NTRACK; i++)
        idm_ep_fix(&set.trk[i]);
    for (i = 0; i < NPAT; i++)           /* (0.25) a 0.24 PUNCH lane: into bits */
        idm_lane_fix(&pat[i][0]);
    idm_lane_fix(&set.trk[0]);
}

void app_init(void)
{
    uint32_t u;
    idm_init();
    if (plat_store_load(OBJ_USER, ubank, sizeof ubank) != (int)sizeof ubank)   /* (0.37) the USER sounds */
        memset(ubank, 0, sizeof ubank);
    for (u = 0; u < NUSER; u++)
        if (ubank[u].used && (ubank[u].sound >= NSOUND || ubank[u].used != 1u))
            memset(&ubank[u], 0, sizeof ubank[u]);
    if (plat_store_load(OBJ_SPK, spk, sizeof spk) != (int)sizeof spk)   /* (0.25) the song's PUNCH track */
        memset(spk, 0, sizeof spk);
    idm_ep_fix_all();
    if (!set.fx_init || set.dly_time >= NFXTIME)
        idm_fx_defaults();
    if (set.pk_ch > 16u)                 /* (settings from before PADS: zeros, but in case) */
        set.pk_ch = 0;
    set.usb_host = 0;                    /* (0.21.1) a start is a computer's: a controller asked for each time, the
                                          * installer and a computer never shut out by one left set */
    if (!set.punch_init) {               /* (settings from before PUNCH) */
        set.punch_init = 1;
        set.pk_sweep = 48;               /* 1/2 bar */
        set.pk_reso = 40;
        set.pk_crush = 80;
        set.pk_throw = 100;
    }
}
static volatile uint8_t undo_reset = 1;   /* (0.35, UNDO below: a song or a backup loaded, nothing to undo) */
/* (0.34) backup and restore over USB (fm1-base's device/backup.c; the site's pulse/backup/ page) */
int app_backup_playing(void) { return playing != 0; }   /* (no restore while playing: STOP FIRST) */
void app_backup_flush(void)              /* a backup starts: what isn't saved yet, saved */
{
    if (idm_save_all() == 0)
        set_dirty = 0;
}
void app_backup_hold(int on) { backup_hold = (uint8_t)(on != 0); }
void app_backup_restored(void)           /* everything from the flash again */
{
    app_init();
    undo_reset = 1;
    set_dirty = 0;
}
/* (0.35) UNDO (OCT DN) and REDO (OCT UP): the live tracks as they were before the last edit. A frame watches them
 * (idm_undo_watch): the first change after a still moment keeps the still state (undo_buf); once they've been still
 * 0.7 s, that's the next still state (undo_shadow). Another pattern, a song loaded: nothing to undo */
static track_t undo_buf[NTRACK] PLAT_POOL, undo_shadow[NTRACK] PLAT_POOL;
static uint32_t undo_hash, undo_at;
static uint8_t undo_ok, undo_editing, undo_done, undo_pat = 0xFFu;
static uint32_t idm_sum(const void *p, uint32_t n);
static void idm_undo_watch(void)
{
    uint32_t h = idm_sum(set.trk, sizeof set.trk), now = plat_ms();
    if (undo_reset || set.pat != undo_pat) {
        memcpy(undo_shadow, set.trk, sizeof undo_shadow);
        undo_hash = h;
        undo_pat = set.pat;
        undo_ok = undo_editing = undo_done = 0;
        undo_reset = 0;
        return;
    }
    if (h != undo_hash) {
        if (!undo_editing) {             /* an edit begins: what was there before it */
            memcpy(undo_buf, undo_shadow, sizeof undo_buf);
            undo_ok = 1;
            undo_done = 0;
            undo_editing = 1;
        }
        undo_hash = h;
        undo_at = now;
    } else if (undo_editing && now - undo_at > 700u) {
        memcpy(undo_shadow, set.trk, sizeof undo_shadow);
        undo_editing = 0;
    }
}
static int idm_undo(int redo)            /* OCT DN: back to before the last edit; OCT UP: forward again. 1: done */
{
    static track_t tmp;
    uint32_t t;
    if (!undo_ok || undo_done != (uint8_t)redo)
        return 0;
    for (t = 0; t < NTRACK; t++) {
        tmp = set.trk[t];
        set.trk[t] = undo_buf[t];
        undo_buf[t] = tmp;
    }
    memcpy(undo_shadow, set.trk, sizeof undo_shadow);
    undo_hash = idm_sum(set.trk, sizeof set.trk);
    undo_editing = 0;
    undo_done = (uint8_t)!redo;
    set_dirty = 1;
    return 1;
}
static int idm_song_load(int slot);
static void idm_init(void)
{
    uint32_t i, t, sz = sizeof pat / NBANK, ok = 1;
    idm_settings_defaults();             /* (the default tracks, for any pattern that's missing) */
    for (i = 0; i < NPAT; i++)
        idm_copy_pattern(i);
    for (t = 0; t < NTRACK; t++)         /* (what a song is packed against: a track never changed is zeros) */
        def_trk[t] = set.trk[t];
    if (plat_store_load(OBJ_SETTINGS, &set, SET_SAVED) != (int)SET_SAVED || !idm_settings_ok()) {
        idm_settings_defaults();
        for (i = 0; i < NBANK; i++)
            pat_saved[i] = 0;
#ifdef PLAT_HOST
        if (getenv("IDM_NO_DEMO") && *getenv("IDM_NO_DEMO"))   /* (the simulator's tests: the plain tracks) */
            return;
#endif
        if (NDEMO)                       /* a first start: the first demo song (0.16) */
            idm_song_load(-1);
        return;
    }
    for (i = 0; i < NBANK; i++) {        /* the patterns: each whole and sound, or the default tracks */
        uint8_t *bank = (uint8_t *)pat + i * sz;
        if (plat_store_load(BANK_OBJ(i), bank, sz) != (int)sz)
            ok = 0;
        for (t = 0; t < NTRACK && ok; t++)
            if (!idm_track_ok(&pat[i][t]))
                ok = 0;
        if (!ok) {
            settings_t keep = set;
            idm_settings_defaults();
            for (t = 0; t < NTRACK; t++)
                pat[i][t] = set.trk[t];
            set = keep;
            ok = 1;
        }
        pat_saved[i] = idm_sum(bank, sz);
    }
    idm_live_from_pattern();
}

/* ------------------------------------------------------------------ songs --- *
 * A song (0.16): the settings as saved and all 16 patterns, in up to SONG_PARTS objects of a slot (the demo: built
 * in, demo_song.h). Packed: a header, then the bytes (the settings', then the patterns', each XORed with its track's
 * default, so what was never changed is zeros) coded in runs: a byte c < 128, then c + 1 bytes as they are; c >= 128,
 * then one byte, c - 125 times. Loading checks the whole song first (its length and sum), then replaces the patterns;
 * the MIDI settings and the volume stay the FM-1's. */
#define SONG_MAGIC 0x534D4449u           /* "IDMS" */
#define SONG_HEAD1 24u                   /* a header's bytes before 0.17's name (ver 1); with it (ver 2), 36 */
#define SONG_NAME 12u
typedef struct {
    uint32_t magic;
    uint16_t set_len, trk_len;           /* SET_SAVED and a track's size when saved: the same, or it isn't loaded */
    uint32_t raw, sum;                   /* the bytes unpacked, their FNV-1a */
    uint32_t packed;                     /* the packed bytes after the header, across the parts */
    uint8_t bpm, npat, chain, ver;       /* for the list: its tempo, the patterns not plain, the chain's length */
    char name[SONG_NAME];                /* (ver 2) its name, capitals, 0-padded; ver 1: none */
} song_hdr_t;
#define SONG_DEMO0 9u                    /* song_slot: the built-in demos from here, then INIT */
#define SONG_INIT (SONG_DEMO0 + NDEMO)
#define SONG_RAW0 (SET_SAVED + (uint32_t)sizeof pat)   /* (before 0.25: no PUNCH track) */
#define SONG_RAW (SONG_RAW0 + (uint32_t)sizeof spk)
#define SONG_ROOM (SONG_PARTS * PLAT_STORE_MAX)

static uint8_t idm_song_raw(uint32_t o)  /* byte o of the song as it is (the patterns' XORed with the defaults) */
{
    if (o < SET_SAVED)
        return ((const uint8_t *)&set)[o];
    if (o >= SONG_RAW0)                  /* (0.25) the song's PUNCH track, after the patterns */
        return ((const uint8_t *)spk)[o - SONG_RAW0];
    o -= SET_SAVED;
    return ((const uint8_t *)pat)[o] ^ ((const uint8_t *)def_trk)[o % sizeof def_trk];
}

static struct {                          /* writing a song: counting, or into the parts */
    uint32_t slot, part, at, total;
    int count, err;
} sw;
static void idm_song_put(uint8_t b)
{
    sw.total++;
    if (sw.count || sw.err)
        return;
    if (sw.at == PLAT_STORE_MAX) {
        if (sw.part + 1u >= SONG_PARTS || plat_store_save(OBJ_SONG_0 + sw.slot * SONG_PARTS + sw.part, song_buf,
                                                          PLAT_STORE_MAX)) {
            sw.err = 1;
            return;
        }
        sw.part++;
        sw.at = 0;
    }
    song_buf[sw.at++] = b;
}
static void idm_song_pack(void)
{
    uint32_t o = 0, n = SONG_RAW, i;
    while (o < n) {
        uint8_t b = idm_song_raw(o);
        uint32_t r = 1, st, l = 0;
        while (o + r < n && r < 130u && idm_song_raw(o + r) == b)
            r++;
        if (r >= 3u) {                   /* a run */
            idm_song_put((uint8_t)(125u + r));
            idm_song_put(b);
            o += r;
            continue;
        }
        st = o;                          /* bytes as they are, up to the next run of three */
        while (o < n && l < 128u) {
            uint8_t c = idm_song_raw(o);
            if (o + 2u < n && idm_song_raw(o + 1u) == c && idm_song_raw(o + 2u) == c)
                break;
            o++;
            l++;
        }
        idm_song_put((uint8_t)(l - 1u));
        for (i = st; i < st + l; i++)
            idm_song_put(idm_song_raw(i));
    }
}

static uint32_t idm_song_npat(void)      /* the patterns not plain (any track not the default) */
{
    uint32_t p, t, n = 0;
    for (p = 0; p < NPAT; p++)
        for (t = 0; t < NTRACK; t++) {
            track_t a = pat[p][t], d = def_trk[t];
            a.level = d.level;           /* (the mixer's: not the pattern's) */
            a.mute = d.mute;
            a.solo = d.solo;
            if (memcmp(&a, &d, sizeof a)) {
                n++;
                break;
            }
        }
    return n;
}

/* SAVE into slot (0..7), named name (SONG_NAME chars): 0 ok, 1 too big, 2 the flash refused, 3 playing */
static int idm_song_save(uint32_t slot, const char *name)
{
    song_hdr_t h;
    uint32_t i, sum = 2166136261u;
    const uint8_t *hb = (const uint8_t *)&h;
    if (playing)
        return 3;
    if (idm_save_all())                  /* (the live tracks into their pattern, the mixer into the settings) */
        return 2;
    set.song_slot = (uint8_t)(slot + 1u);
    for (i = 0; i < SONG_RAW; i++)
        sum = (sum ^ idm_song_raw(i)) * 16777619u;
    sw.count = 1;
    sw.total = 0;
    idm_song_pack();
    if (sw.total + sizeof h > SONG_ROOM)
        return 1;
    h.magic = SONG_MAGIC;
    h.set_len = (uint16_t)SET_SAVED;
    h.trk_len = (uint16_t)sizeof(track_t);
    h.raw = SONG_RAW;
    h.sum = sum;
    h.packed = sw.total;
    h.bpm = set.bpm;
    h.npat = (uint8_t)idm_song_npat();
    h.chain = set.song_len;
    h.ver = 2;
    for (i = 0; i < SONG_NAME; i++)
        h.name[i] = name[i];
    sw.count = sw.err = 0;
    sw.slot = slot;
    sw.part = sw.at = sw.total = 0;
    for (i = 0; i < sizeof h; i++)
        idm_song_put(hb[i]);
    idm_song_pack();
    if (!sw.err && plat_store_save(OBJ_SONG_0 + slot * SONG_PARTS + sw.part, song_buf, sw.at))
        sw.err = 1;
    for (i = sw.part + 1u; i < SONG_PARTS && !sw.err; i++)   /* (a longer song's parts from before: gone) */
        plat_store_save(OBJ_SONG_0 + slot * SONG_PARTS + i, song_buf, 0);
    set_dirty = 1;
    return sw.err ? 2 : 0;
}

static void idm_song_clear(uint32_t slot)
{
    uint32_t i;
    for (i = 0; i < SONG_PARTS; i++)
        plat_store_save(OBJ_SONG_0 + slot * SONG_PARTS + i, song_buf, 0);
    if (set.song_slot == slot + 1u)
        set.song_slot = 0;
}

static struct {                          /* reading a song: from its parts, or from the demo */
    const uint8_t *demo;
    uint32_t slot, part, at, len, end;
} sr;
static int idm_song_get(void)
{
    if (sr.demo)
        return sr.at < sr.end ? sr.demo[sr.at++] : -1;
    if (sr.at >= sr.len) {
        int n;
        if (++sr.part >= SONG_PARTS)
            return -1;
        n = plat_store_load(OBJ_SONG_0 + sr.slot * SONG_PARTS + sr.part, song_buf, PLAT_STORE_MAX);
        if (n <= 0)
            return -1;
        sr.len = (uint32_t)n;
        sr.at = 0;
    }
    return song_buf[sr.at++];
}
static void idm_song_open(int slot)       /* (slot -1 - d: built-in demo d) */
{
    sr.demo = slot < 0 ? DEMO_SONGS[-1 - slot] : 0;
    sr.end = slot < 0 ? DEMO_LEN[-1 - slot] : 0u;
    sr.slot = slot < 0 ? 0u : (uint32_t)slot;
    sr.part = (uint32_t)-1;
    sr.at = sr.len = 0;
}
static int idm_song_head(song_hdr_t *h)
{
    uint32_t i;
    uint8_t *hb = (uint8_t *)h;
    for (i = 0; i < sizeof *h; i++) {
        int c;
        if (i == SONG_HEAD1 && hb[SONG_HEAD1 - 1u] < 2u) {   /* (ver 1: no name) */
            for (; i < sizeof *h; i++)
                hb[i] = 0;
            break;
        }
        if ((c = idm_song_get()) < 0)
            return -1;
        hb[i] = (uint8_t)c;
    }
    return h->magic == SONG_MAGIC && h->set_len == SET_SAVED && h->trk_len == sizeof(track_t) &&
           (h->raw == SONG_RAW || h->raw == SONG_RAW0) ? 0 : -1;
}
static int idm_song_unpack(const song_hdr_t *h, int write)   /* 0: whole and sound (written, if write) */
{
    uint32_t o = 0, sum = 2166136261u, k, n;
    while (o < h->raw) {
        int c = idm_song_get(), b = 0;
        if (c < 0)
            return -1;
        n = c >= 128 ? (uint32_t)c - 125u : (uint32_t)c + 1u;
        if (c >= 128 && (b = idm_song_get()) < 0)
            return -1;
        for (k = 0; k < n; k++) {
            uint8_t v;
            if (c < 128 && (b = idm_song_get()) < 0)
                return -1;
            if (o >= h->raw)
                return -1;
            v = (uint8_t)b;
            sum = (sum ^ v) * 16777619u;
            if (write) {
                if (o < SET_SAVED)
                    ((uint8_t *)&set)[o] = v;
                else if (o >= SONG_RAW0)
                    ((uint8_t *)spk)[o - SONG_RAW0] = v;
                else
                    ((uint8_t *)pat)[o - SET_SAVED] = v ^ ((const uint8_t *)def_trk)[(o - SET_SAVED) % sizeof def_trk];
            }
            o++;
        }
    }
    return sum == h->sum ? 0 : -2;
}
/* a slot's header, for the list: 0 there */
static int idm_song_info(int slot, song_hdr_t *h)
{
    if (slot < 0) {
        idm_song_open(slot);
        return idm_song_head(h);
    }
    if (plat_store_head(OBJ_SONG_0 + (uint32_t)slot * SONG_PARTS, h, sizeof *h) < (int)SONG_HEAD1)
        return -1;
    if (h->ver < 2u)
        memset(h->name, 0, SONG_NAME);
    return h->magic == SONG_MAGIC && h->set_len == SET_SAVED && h->trk_len == sizeof(track_t) ? 0 : -1;
}
/* LOAD slot (0..7; -1 - d built-in demo d; SONG_LOAD_INIT the plain song): 0 ok, 1 empty or not whole, 3 playing */
#define SONG_LOAD_INIT (-100)
static int idm_song_load(int slot)
{
    undo_reset = 1;                      /* (0.35: nothing to undo across a song) */
    song_hdr_t h;
    uint8_t clk = set.clk_out, ci = set.ch_in, co = set.ch_out, vol = set.volume, pc = set.pk_ch, pb = set.pk_base,
            uh = set.usb_host;
    uint32_t i;
    if (playing)
        return 3;
    if (slot == SONG_LOAD_INIT) {        /* INIT: the settings' defaults, every pattern the plain tracks */
        idm_settings_defaults();
        for (i = 0; i < NPAT * NTRACK; i++)
            pat[i / NTRACK][i % NTRACK] = def_trk[i % NTRACK];
        memset(spk, 0, sizeof spk);
    } else {
        idm_song_open(slot);
        if (idm_song_head(&h) || idm_song_unpack(&h, 0))   /* (checked whole before anything changes) */
            return 1;
        idm_song_open(slot);
        idm_song_head(&h);
        memset(spk, 0, sizeof spk);      /* (a song from before 0.25: no PUNCH track) */
        idm_song_unpack(&h, 1);
    }
    spk_dirty = 1;
    set.clk_out = clk;                   /* (the FM-1's, not the song's) */
    set.ch_in = ci;
    set.ch_out = co;
    set.volume = vol;
    set.pk_ch = pc;
    set.pk_base = pb;
    set.usb_host = uh;
    set.song_slot = (uint8_t)(slot == SONG_LOAD_INIT ? SONG_INIT : slot < 0 ? SONG_DEMO0 + (uint32_t)(-1 - slot)
                                                                            : (uint32_t)slot + 1u);
    if (!idm_settings_ok())
        idm_settings_defaults();
    for (i = 0; i < NPAT * NTRACK; i++)
        if (!idm_track_ok(&pat[i / NTRACK][i % NTRACK]))
            pat[i / NTRACK][i % NTRACK] = def_trk[i % NTRACK];
    idm_live_from_pattern();
    idm_ep_fix_all();
    for (i = 0; i < NBANK; i++)          /* (every pattern saved again: the song is the project now) */
        pat_saved[i] = 0;
    idm_save_all();
    set_dirty = 0;
    return 0;
}

/* a name for a song (0.17), from seed: one or two made-up words, sometimes a number; capitals, up to SONG_NAME - 1 */
static void idm_song_name(uint32_t seed, char *out)
{
    static const char *const ON[] = {"K", "V", "Z", "DR", "TR", "PH", "GL", "QU", "X", "SN", "BR", "CH",
                                     "M", "R", "S", "T", "N", "L", "H", "SK", "GR", "TH", "SP", "FL"};
    static const char *const NU[] = {"A", "E", "I", "O", "U", "Y", "AE", "OU", "EI", "IO", "UA", "A"};
    static const char *const CO[] = {"X", "N", "M", "L", "R", "K", "TH", "SK", "NT", "Z", "", "", "LT", "RN", "S", "V"};
    static const char *const SUF[] = {" 2", " 07", " 9", " XI", " MK2", " 303", " 23", " 1", " 44", " 0"};
    uint32_t x = seed * 2654435761u + 0x9E3779B9u, n = 0, w, words, k;
    char *o = out;
#define NM_NEXT() (x ^= x << 13, x ^= x >> 17, x ^= x << 5, x)
    words = NM_NEXT() % 3u == 0u ? 2u : 1u;
    for (w = 0; w < words; w++) {
        uint32_t syl = (words == 1u ? 2u : 1u) + (NM_NEXT() % 2u);
        if (w)
            o[n++] = ' ';
        for (k = 0; k < syl; k++) {
            const char *parts[3] = {ON[NM_NEXT() % 24u], NU[NM_NEXT() % 12u], k + 1u == syl ? CO[NM_NEXT() % 16u] : ""};
            uint32_t q;
            for (q = 0; q < 3u; q++) {
                const char *c = parts[q];
                while (*c && n < SONG_NAME - 1u)
                    o[n++] = *c++;
            }
        }
    }
    if (words == 1u && NM_NEXT() % 3u == 0u) {   /* (sometimes a number after it) */
        const char *c = SUF[NM_NEXT() % 10u];
        if (n + 4u < SONG_NAME)
            while (*c && n < SONG_NAME - 1u)
                o[n++] = *c++;
    }
    while (n < SONG_NAME)
        o[n++] = 0;
#undef NM_NEXT
}

/* ------------------------------------------------------------- chance --- */
static track_t undo_trk[NTRACK];
static uint8_t undo_ok;

static void idm_roll_track(track_t *s, float d, uint32_t what)
{
    uint32_t k;
    if (what == 0u || what == 3u)        /* SOUND: its four knobs */
        for (k = 0; k < 4u; k++)
            s->knob[k] = (uint8_t)clamp((int32_t)s->knob[k] + (int32_t)(idm_rand() % 129u) * (int32_t)(d * 100.0f) / 100 - (int32_t)(64.0f * d), 0, 127);
    if ((what == 0u || what == 3u) && idm_eng(s))   /* (0.21) a track of sixteen: the four the knobs were, and TUNE's */
        for (k = 0; k < 4u; k++) {              /* neighbours too: the page FM, MOD (the sound's shape, not its type) */
            uint32_t p = EP_PAGE[idm_eng(s)][k & 1u][k];
            if (p != EP_NONE && !(idm_eng(s) == ENG_FMD && p == FMD_MODE))
                s->ep[p] = (uint8_t)clamp((int32_t)s->ep[p] + (int32_t)(idm_rand() % 129u) * (int32_t)(d * 100.0f) / 100 - (int32_t)(64.0f * d), 0, 127);
        }
    if (what == 2u || what == 3u) {      /* STEPS: how many */
        int32_t span = (int32_t)(8.0f * d);
        s->steps = (uint8_t)clamp((int32_t)s->steps + (span ? (int32_t)(idm_rand() % (uint32_t)(2 * span + 1)) - span : 0), 2, MAXSTEPS);
        s->hits &= idm_mask(s->steps);
        s->rot %= s->steps;
    }
    if (what == 1u || what == 3u) {      /* HITS: a new pattern, about as many as before (none stays none) */
        uint32_t n = idm_count(s->hits);
        if (n) {
            int32_t span = (int32_t)((float)s->steps * 0.5f * d + 0.5f);
            n = (uint32_t)clamp((int32_t)n + (span ? (int32_t)(idm_rand() % (uint32_t)(2 * span + 1)) - span : 0), 1, s->steps);
            s->hits = idm_euclid(n, s->steps);
            if (d > 0.5f)                /* deep: scatter them, not only spread them */
                for (k = 0; k < s->steps; k++)
                    if ((idm_rand() & 255u) < (uint32_t)(d * 60.0f))
                        s->hits ^= (uint16_t)(1u << k);
            s->hits = idm_turn(s->hits, s->steps, (int32_t)(idm_rand() % s->steps));
        }
    }
}

static void idm_roll(void)
{
    float d = (float)set.rnd_depth / 127.0f;
    uint32_t t;
    for (t = 0; t < NTRACK; t++)
        undo_trk[t] = set.trk[t];
    undo_ok = 1;
    seed ^= plat_ms() * 2654435761u + 1u;
    for (t = 0; t < NTRACK; t++)
        if (set.rnd_who == 1u || t == set.sel)
            idm_roll_track(&set.trk[t], d, set.rnd_what);
    set_dirty = 1;
}

static void idm_each_bar(void)           /* MUTATE moves a hit to a neighbouring step; DRIFT nudges a knob */
{
    float m = (float)set.mutate / 127.0f, d = (float)set.drift / 127.0f;
    uint32_t t, j;
    for (t = 0; t < NTRACK; t++) {
        track_t *s = &set.trk[t];
        if (s->hits && (float)(idm_rand() % 1000u) < m * 350.0f) {
            uint32_t k = idm_rand() % s->steps, to = (k + (idm_rand() & 1u ? 1u : s->steps - 1u)) % s->steps;
            if ((s->hits >> k & 1u) && !(s->hits >> to & 1u)) {
                s->hits = (uint16_t)((s->hits & ~(1u << k)) | (1u << to));
                s->lock[to] = s->lock[k];
                s->lock[k] = 0;
                for (j = 0; j < 4u; j++) {
                    s->sknob[to][j] = s->sknob[k][j];
                    s->sknob[k][j] = KNOB_FREE;
                    s->sfx[to][j] = s->sfx[k][j];
                    s->sfx[k][j] = 0;
                }
                for (j = 0; j < NSF; j++) {
                    s->st[to][j] = s->st[k][j];
                    s->st[k][j] = KNOB_FREE;
                }
            }
        }
        if (s->hits && (float)(idm_rand() % 1000u) < d * 450.0f) {
            uint32_t k = idm_rand() & 3u;
            s->knob[k] = (uint8_t)clamp((int32_t)s->knob[k] + (int32_t)(idm_rand() % 11u) - 5, 0, 127);
            if (idm_eng(s)) {            /* (0.21) a track of sixteen: one of its page-one four */
                uint32_t p = EP_PAGE[idm_eng(s)][0][k];
                if (p != EP_NONE)
                    s->ep[p] = (uint8_t)clamp((int32_t)s->ep[p] + (int32_t)(idm_rand() % 11u) - 5, 0, 127);
            }
        }
    }
}

/* ------------------------------------------------------------------------ UI --- */
#define SPLASH_MS 1800u
enum { CTX_HOME, CTX_SEQ, CTX_EDIT, CTX_HELP, CTX_ENV, CTX_LFO, CTX_FX, NCTX };   /* CTX_HELP: GLO, Global then help */
#define NHELP 8
enum { GP_SONGS, GP_MIDI, GP_AUDIO, GP_ABOUT, GP_CPU, GP_USER, GP_HELP };   /* (0.37.1: USER, the user sounds) */   /* GLO's pages: these, then the help pages (0.32: CPU) */
enum { HP_ORBITS, HP_CLOCK, HP_MIXER, HP_CHANCE, HP_SONG, NHOME };
enum { SP_PATTERN, SP_MOTION, NSEQ };
enum { EP_SOUND, EP_TRIG, EP_TIME, EP_FX, EP_P2, EP_P3, EP_P4, NEDIT };   /* EP_P2 ..: (0.21) more SOUND pages */
enum { NP_AMP, NP_FILTER, NP_EQ, NP_PAN, NENV };
enum { FP_SEND, FP_DELAY, FP_REVERB, FP_PUNCH, NFX };   /* FX: the track's sends and CRUSH; the bus's delay, reverb (all tracks') */
static const uint8_t NPAGE[NCTX] = {NHOME, NSEQ, NEDIT, GP_HELP + NHELP, NENV, 3, NFX};   /* LFO: 1, 2, GEN (0.27) */
static const char *const PAGE_NAME[NCTX][GP_HELP + NHELP] = {
    {"ORBITS", "CLOCK", "MIXER", "CHANCE", "SONG"}, {"PATTERN", "MOTION"}, {"SOUND", "TRIG", "TIME", "FX", "SOUND 2", "SOUND 3", "SOUND 4"},
    {"SONGS", "MIDI", "AUDIO", "ABOUT", "CPU", "USER", "BASICS", "SOUNDS", "STEPS", "PATTERNS", "SONG", "ENV", "LFO", "FX"}, {"AMP", "FILTER", "EQ", "PAN"},
    {"LFO 1", "LFO 2", "GEN"}, {"SEND", "DELAY", "REVERB", "PUNCH"}};
static struct {
    uint32_t keys, btn, boot;
    uint32_t knob_at, overlay_until;
    int32_t overlay_step;                /* (0.22.1) the overlay a step's sound (-1: the track's) */
    int32_t knob_last;
    char msg[2][20];
    uint32_t msg_until, bars_done;
    uint8_t ctx, page[NCTX], redraw;
    int8_t step_held;                    /* SEQ: the white key held (-1 none); turning PRESET locks a sound to it */
    int8_t step_edit;                    /* EDIT on one step (-1: the track): a step held in SEQ, then EDIT */
    uint8_t step_locked, sel_used;       /* PRESET turned while it was held; SEL held for a combination */
    uint8_t song_cur;                    /* SONG: the chain entry the cursor is on (song_len: past the end, to add) */
    uint8_t help_from, viz, glo_used;    /* GLO: tapped, the help pages (help_from: where it came from); held, viz */
    uint32_t glo_at;
} ui;

void app_say(const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < 19u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 19u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1200u;
    ui.redraw = 1;
    if (ann_on()) {
        char t[44];
        uint32_t n = 0;
        for (i = 0; ui.msg[0][i] && n < 20u; i++)
            t[n++] = ui.msg[0][i];
        t[n++] = ' ';
        for (i = 0; ui.msg[1][i] && n < 42u; i++)
            t[n++] = ui.msg[1][i];
        t[n] = 0;
        ann_say(t, 0, ANN_NOW);
    }
}

static track_t *cur(void) { return &set.trk[set.sel]; }

static uint8_t stepu(uint8_t v, int32_t e, int32_t mul, int32_t lo, int32_t hi);
/* EDIT's pages (0.21): a track of sixteen has one SOUND page for each four (EP_NPAGE), then TRIG, TIME, FX */
static uint32_t idm_edit_order(uint8_t *o)
{
    uint32_t n = 0, i, np = EP_NPAGE[idm_eng(cur())];
    o[n++] = EP_SOUND;
    for (i = 1; i < np; i++)
        o[n++] = (uint8_t)(EP_P2 + i - 1u);
    o[n++] = EP_TRIG;
    o[n++] = EP_TIME;
    o[n++] = EP_FX;
    return n;
}
static int32_t idm_sp(uint32_t pg)       /* which SOUND page (-1: not one) */
{
    return pg == EP_SOUND ? 0 : pg >= EP_P2 && pg <= EP_P4 ? (int32_t)(pg - EP_P2 + 1u) : -1;
}
static void idm_edit_fix(void)           /* (another track, another sound: a SOUND page it hasn't, its first) */
{
    int32_t sp = idm_sp(ui.page[CTX_EDIT]);
    if (sp > 0 && sp >= (int32_t)EP_NPAGE[idm_eng(cur())])
        ui.page[CTX_EDIT] = EP_SOUND;
}
static uint32_t idm_ep_click(uint32_t eng, uint32_t p, uint32_t v, int32_t e)   /* a parameter turned a click */
{
    if (eng == ENG_FMD && p == FMD_RATIO)         /* the next ratio of the table */
        return (uint32_t)clamp((int32_t)(v & ~3u) + 2 + (e > 0 ? 4 : -4), 2, 126);
    if (eng == ENG_FMD && p == FMD_MODE)
        return e > 0 ? 127u : 0u;
    if (eng == ENG_NZV && p == NZV_TYPE)
        return (uint32_t)clamp((int32_t)(v >> 5) + (e > 0 ? 1 : -1), 0, 3) * 32u + 16u;
    if (eng == ENG_NZV && p == NZV_FILT)
        return (uint32_t)clamp((int32_t)(v * 3u / 128u) + (e > 0 ? 1 : -1), 0, 2) * 43u + 21u;
    return stepu((uint8_t)v, e, 2, 0, 127);
}
static uint16_t trk_col(uint32_t t) { return TRACK_COLOUR[t & 7u]; }

static int white_index(uint32_t k)
{
    static const uint8_t WK[16] = PLAT_WHITE_KEYS;
    int i;
    for (i = 0; i < 16; i++)
        if (WK[i] == k)
            return i;
    return -1;
}

static void idm_play(uint32_t k, uint32_t vel)   /* a key plays the track's sound, a semitone a key */
{
    track_t *s = cur();
    uint8_t kn[4];
    uint32_t snd = s->sound;
    int32_t note = s->note, semis = clamp((int32_t)k - 12, -24, 24);
    if (ui.ctx == CTX_EDIT && ui.page[CTX_EDIT] == EP_TRIG) {   /* TRIG: a key sets the pitch (the middle C: none) */
        if (ui.step_edit >= 0) {
            s->st[ui.step_edit][SF_PITCH] = (uint8_t)(64 + semis);
            s->hits |= (uint16_t)(1u << ui.step_edit);
        } else
            s->note = (uint8_t)clamp((int32_t)SOUND[s->sound].note + semis, 12, 115);
        set_dirty = 1;
        ui.redraw = 1;
        k = 12;                          /* (and plays it, at that pitch) */
    }
    if (ui.ctx == CTX_EDIT && ui.step_edit >= 0) {   /* EDIT on a step: the keys play that step's sound */
        snd = idm_step_knobs(s, (uint32_t)ui.step_edit, kn);
        note = idm_step_note(s, (uint32_t)ui.step_edit, snd);
    } else {
        uint32_t i;
        for (i = 0; i < 4u; i++)
            kn[i] = s->knob[i];
    }
    idm_hit_trk(set.sel, s, ui.ctx == CTX_EDIT && ui.step_edit >= 0 ? (uint32_t)ui.step_edit : MAXSTEPS, snd,
                note + (int32_t)set.tune - 12 - 12 + (int32_t)k, 0.35f + 0.65f * (float)vel / 127.0f, kn);
    env_trig[set.sel] = 1;
    trk_pulse[set.sel] = 1.0f;
}

static uint8_t stepu(uint8_t v, int32_t e, int32_t mul, int32_t lo, int32_t hi) { return (uint8_t)clamp((int32_t)v + e * mul, lo, hi); }

/* TRIG or TIME value f turned by e: the step's own (from what it plays now) in EDIT on a step, else the track's */
static const uint8_t SF_STEP[NSF] = {1, 4, 4, 1, 1, 2, 1, 4};   /* how far a detent moves each */
static void idm_tt_turn(track_t *s, uint32_t f, int32_t e)
{
    int32_t lo = 0, hi = 127, v;
    if (f == SF_RATCHET) {
        lo = 1;
        hi = 8;
    } else if (f == SF_COND)
        hi = NCOND - 1;
    else if (f == SF_TRIG)
        hi = 2 * NTRACK;                 /* (0.33: 1-8 trigger that track, 9-16 cut it) */
    if (f == SF_RATCHET || f == SF_COND || f == SF_TRIG)
        e = e > 0 ? 1 : -1;
    if (ui.step_edit >= 0) {
        uint32_t w = (uint32_t)ui.step_edit;
        v = idm_sf(s, w, f) + e * SF_STEP[f];
        if (f == SF_PITCH)
            s->st[w][f] = (uint8_t)(64 + clamp(v, -24, 24));
        else
            s->st[w][f] = (uint8_t)clamp(v, lo, hi);
        s->hits |= (uint16_t)(1u << w);  /* (a step with values of its own is a hit) */
        return;
    }
    switch (f) {
    case SF_PITCH: {                     /* the track's note: up to two octaves either way of its sound's */
        int32_t base = SOUND[s->sound].note;
        s->note = (uint8_t)clamp(clamp((int32_t)s->note + e, base - 24, base + 24), 12, 115);
        break;
    }
    case SF_VOL:
        s->level = (uint8_t)clamp((int32_t)s->level + e * 4, 0, 127);
        break;
    case SF_CHANCE:
        s->chance = (uint8_t)clamp((int32_t)s->chance + e * 4, 0, 127);
        break;
    case SF_RATCHET:
        s->ratchet = (uint8_t)clamp((int32_t)s->ratchet + e, 1, 8);
        break;
    case SF_COND:
        s->cond = (uint8_t)clamp((int32_t)s->cond + e, 0, NCOND - 1);
        break;
    case SF_OFFSET:
        s->offset = (uint8_t)clamp((int32_t)s->offset + e * 2, 0, 127);
        break;
    case SF_TRIG:
        s->trig = (uint8_t)clamp((int32_t)s->trig + e, 0, 2 * NTRACK);
        break;
    default:
        s->ramp = (uint8_t)clamp((int32_t)s->ramp + e * 4, 0, 127);
        break;
    }
}

static int8_t stepi(int8_t v, int32_t e, int32_t mul, int32_t lo, int32_t hi) { return (int8_t)clamp((int32_t)v + e * mul, lo, hi); }
static void idm_env_turn(track_t *s, uint32_t page, uint32_t i, int32_t e)
{
    if (page == NP_AMP) {
        if (i == 0u)
            s->env_a = stepu(s->env_a, e, 2, 0, 127);
        else if (i == 1u)
            s->env_h = stepu(s->env_h, e, 2, 0, 127);
        else if (i == 2u)
            s->env_d = stepu(s->env_d, e, 2, 0, 127);
        else
            s->env_f = stepi(s->env_f, e, 2, -64, 63);
    } else if (page == NP_FILTER) {
        if (i == 0u) {
            s->f_type = stepu(s->f_type, e > 0 ? 1 : -1, 1, 0, 3);
            if (s->f_type && !s->f_cut)  /* (switched on: from somewhere open) */
                s->f_cut = s->f_type == 2u ? 40u : 100u;
        } else if (i == 1u)
            s->f_cut = stepu(s->f_cut, e, 2, 0, 127);
        else if (i == 2u)
            s->f_res = stepu(s->f_res, e, 2, 0, 127);
        else
            s->f_drive = stepu(s->f_drive, e, 2, 0, 127);
    } else if (page == NP_PAN) {
        if (i == 0u)
            s->pan = stepi(s->pan, e, 2, -64, 63);
        else if (i == 1u)
            s->width = stepi(s->width, e, 2, -64, 63);
    } else {
        if (i == 0u)
            s->eq_lo = stepi(s->eq_lo, e, 3, -63, 63);
        else if (i == 1u)
            s->eq_mid = stepi(s->eq_mid, e, 3, -63, 63);
        else if (i == 2u)
            s->eq_hi = stepi(s->eq_hi, e, 3, -63, 63);
        else
            s->eq_freq = stepi(s->eq_freq, e, 2, -64, 63);
    }
}

/* the SONGS page's list: INIT, the built-in demos, the slots */
#define NENTRY (1u + NDEMO + NSONG)
#define ENTRY_SLOT0 (1u + NDEMO)
static uint8_t song_cur = ENTRY_SLOT0, song_arm, song_seen;   /* the entry chosen; the key pressed once; the list read */
static uint32_t song_arm_at, song_seed;
static song_hdr_t song_list[NENTRY];
static int8_t song_have[NENTRY];
static char song_pend[SONG_NAME];        /* the name a SAVE gives (K2 rolls another; K3, K4 spell it, 0.33) */
static uint8_t song_curs;                /* (0.33) the letter K4 turns */
static void idm_spell_in(char *nm, uint32_t len, uint32_t c, int32_t e)   /* the letter at c of nm (len, 0-padded)
                                                                           * turned; a gap before it spaces, none at
                                                                           * the end (0.37.1: song and user names) */
{
    static const char CH[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-";
    uint32_t i, at = 0, n = sizeof CH - 1u;
    if (c >= len)
        return;
    for (i = 0; i < c; i++)
        if (!nm[i])
            nm[i] = ' ';
    for (i = 0; i < n; i++)
        if (CH[i] == (nm[c] ? nm[c] : ' '))
            at = i;
    nm[c] = CH[((int32_t)at + (e > 0 ? 1 : -1) + (int32_t)n) % (int32_t)n];
    for (i = len; i > 0u && (nm[i - 1u] == ' ' || !nm[i - 1u]); i--)
        nm[i - 1u] = 0;
}
static void idm_spell(int32_t e)         /* K4: the letter at the cursor turned (a gap before it: spaces) */
{
    idm_spell_in(song_pend, SONG_NAME - 1u, song_curs, e);
    song_pend[SONG_NAME - 1u] = 0;
}
/* (0.37.1) GLO's USER page: the 32 user sounds, K1 one, K3 K4 its name spelled; keys 1 LOAD (onto the track), 2 KEEP
 * (the track's sound into it), 3 CLEAR (twice when it replaces or empties one). The bank saved leaving the page */
static uint8_t user_cur, user_curs, user_arm, user_dirty;
static uint32_t user_arm_at;
static void idm_songs_key(uint32_t w);
static void idm_songs_pend(void);
static void idm_user_key(uint32_t w);
static void idm_knob(uint32_t i, int32_t e)
{
    track_t *s = cur();
    uint32_t k;
    if (ui.ctx == CTX_HELP) {            /* GLO: MIDI, AUDIO (help: the knobs rest) */
        uint32_t gp = ui.page[CTX_HELP];
        if (gp == GP_SONGS) {            /* SONGS: K1 the entry, K2 a name for the next SAVE */
            if (i == 1u && song_cur >= ENTRY_SLOT0) {
                song_seed += (uint32_t)(e > 0 ? 1 : -1);
                idm_song_name(song_seed, song_pend);
                ui.redraw = 1;
                return;
            }
            if (i >= 2u && song_cur >= ENTRY_SLOT0) {   /* (0.33) K3 the letter's place, K4 the letter */
                if (i == 2u)
                    song_curs = (uint8_t)clamp((int32_t)song_curs + (e > 0 ? 1 : -1), 0, (int32_t)SONG_NAME - 2);
                else
                    idm_spell(e);
                ui.redraw = 1;
                return;
            }
            if (i != 0u)
                return;
            song_cur = (uint8_t)clamp((int32_t)song_cur + (e > 0 ? 1 : -1), 0, (int32_t)NENTRY - 1);
            song_arm = 0;
            idm_songs_pend();
            ui.redraw = 1;
            return;
        }
        if (gp == GP_USER) {             /* (0.37.1) USER: K1 a sound, K3 the letter's place, K4 the letter */
            if (i == 0u) {
                user_cur = (uint8_t)clamp((int32_t)user_cur + (e > 0 ? 1 : -1), 0, (int32_t)NUSER - 1);
                user_arm = 0;
            } else if (i == 2u)
                user_curs = (uint8_t)clamp((int32_t)user_curs + (e > 0 ? 1 : -1), 0, 6);
            else if (i == 3u && ubank[user_cur].used) {
                idm_spell_in(ubank[user_cur].name, 7u, user_curs, e);
                ubank[user_cur].name[7] = 0;
                user_dirty = 1;
            }
            ui.redraw = 1;
            return;
        }
        if (gp == GP_MIDI) {
            if (i == 0u)                 /* (0.36) CLOCK: OFF, OUT, IN */
                set.clk_out = (uint8_t)clamp((int32_t)set.clk_out + (e > 0 ? 1 : -1), 0, (int32_t)CLK_IN);
            else if (i == 1u)
                set.ch_in = stepu(set.ch_in, e > 0 ? 1 : -1, 1, 0, 16);
            else if (i == 2u)
                set.ch_out = stepu(set.ch_out, e > 0 ? 1 : -1, 1, 0, 16);
            else {
                set.pk_ch = stepu(set.pk_ch, e > 0 ? 1 : -1, 1, 0, 16);
                punch_midi = 0;          /* (a new channel: nothing held from the old one) */
                punch_held = punch_ui | punch_seq;
            }
        } else if (gp == GP_AUDIO && i == 0u)
            set.volume = stepu(set.volume, e, 4, 0, 127);
        else
            return;
        set_dirty = 1;
        ui.knob_at = plat_ms();
        ui.knob_last = (int32_t)i;
        ui.redraw = 1;
        return;
    }
    if (ui.ctx == CTX_LFO && ui.page[CTX_LFO] == 2u) {   /* (0.27) GEN: LOCK, LENGTH, DEST, RANGE */
        if (i == 0u)
            s->gen_lock = stepu(s->gen_lock, e, 2, 0, 127);
        else if (i == 1u)
            s->gen_len = (uint8_t)clamp((int32_t)(s->gen_len ? s->gen_len : 8u) + (e > 0 ? 1 : -1), 2, 16);
        else if (i == 2u) {
            uint32_t n = idm_eng(s) ? (idm_eng(s) == ENG_FMD ? NFMD : NNZV) : 4u, was = s->gen_dest;
            int32_t at = s->gen_dest == GD_ORDER ? 2 : s->gen_dest >= GD_PITCH ? (int32_t)s->gen_dest + 1 : (int32_t)s->gen_dest;
            at = clamp(at + (e > 0 ? 1 : -1), 0, (int32_t)(GD_P1 + n));   /* (0.30: OFF HITS ORDER PITCH ..) */
            s->gen_dest = (uint8_t)(at == 2 ? (int32_t)GD_ORDER : at > 2 ? at - 1 : at);
            if (s->gen_dest == GD_HITS && was != GD_HITS)
                gen_play[set.sel] = trk_hitsreal[set.sel];   /* (HITS: starting from what was playing) */
        } else
            s->gen_range = stepu(s->gen_range, e, 2, 0, 127);
        set_dirty = 1;
        ui.knob_at = plat_ms();
        ui.knob_last = (int32_t)i;
        ui.redraw = 1;
        return;
    }
    if (ui.ctx == CTX_LFO) {             /* LFO 1, 2: SHAPE, RATE, DEPTH, DEST */
        uint32_t j = ui.page[CTX_LFO] & 1u;
        if (i == 0u)
            s->lfo[j].shape = stepu(s->lfo[j].shape, e > 0 ? 1 : -1, 1, 0, NSHAPE - 1);
        else if (i == 1u)
            s->lfo[j].rate = (int8_t)clamp((int32_t)s->lfo[j].rate + (e > 0 ? 1 : -1), LFO_RATE_MIN, LFO_RATE_MAX);
        else if (i == 2u)
            s->lfo[j].depth = stepi(s->lfo[j].depth, e, 2, -63, 63);
        else
            s->lfo[j].dest = (uint8_t)idm_dest_next(s, s->lfo[j].dest, e > 0 ? 1 : -1);
        set_dirty = 1;
        ui.knob_at = plat_ms();
        ui.knob_last = (int32_t)i;
        ui.redraw = 1;
        return;
    }
    if (ui.ctx == CTX_FX) {              /* FX: the track's SEND page; the bus's DELAY, REVERB */
        uint32_t p = ui.page[CTX_FX];
        if (p == FP_SEND) {
            uint8_t *f[4] = {&s->snd_dly, &s->snd_rev, &s->crush_bits, &s->crush_rate};
            *f[i] = stepu(*f[i], e, 2, 0, 127);
        } else if (p == FP_DELAY) {
            if (i == 0u)
                set.dly_time = stepu(set.dly_time, e > 0 ? 1 : -1, 1, 0, NFXTIME - 1);
            else {
                uint8_t *f[3] = {&set.dly_fb, &set.dly_tone, &set.dly_spread};
                *f[i - 1u] = stepu(*f[i - 1u], e, 2, 0, 127);
            }
        } else if (p == FP_REVERB) {
            uint8_t *f[4] = {&set.rev_size, &set.rev_decay, &set.rev_damp, &set.dly_rev};
            *f[i] = stepu(*f[i], e, 2, 0, 127);
        } else {
            uint8_t *f[4] = {&set.pk_sweep, &set.pk_reso, &set.pk_crush, &set.pk_throw};
            *f[i] = i == 0u ? (uint8_t)(clamp((int32_t)(set.pk_sweep >> 5) + (e > 0 ? 1 : -1), 0, 3) << 5 | 16)
                            : stepu(*f[i], e, 2, 0, 127);   /* (SWEEP: four steps) */
        }
        set_dirty = 1;
        ui.knob_at = plat_ms();
        ui.knob_last = (int32_t)i;
        ui.redraw = 1;
        return;
    }
    if (ui.ctx == CTX_ENV) {             /* ENV: the track's AMP, FILTER, EQ */
        idm_env_turn(s, ui.page[CTX_ENV], i, e);
        set_dirty = 1;
        ui.knob_at = plat_ms();
        ui.knob_last = (int32_t)i;
        ui.redraw = 1;
        return;
    }
    switch (ui.ctx) {
    case CTX_HOME:
        switch (ui.page[CTX_HOME]) {
        case HP_ORBITS:
            if (i == 0u)
                set.density = stepu(set.density, e, 4, 0, 127);
            else if (i == 1u)
                set.groove = stepu(set.groove, e, 4, 0, 127);
            else if (i == 2u)
                set.mutate = stepu(set.mutate, e, 4, 0, 127);
            else
                set.cutoff = stepu(set.cutoff, e, 4, 0, 127);
            break;
        case HP_CLOCK:
            if (i == 0u)
                set.bpm = stepu(set.bpm, e, 1, 60, 200);
            else if (i == 1u)
                set.swing = stepu(set.swing, e, 4, 0, 127);
            else if (i == 2u)
                set.tune = stepu(set.tune, e, 1, 0, 24);
            else
                set.volume = stepu(set.volume, e, 4, 0, 127);
            break;
        case HP_MIXER: {
            uint32_t t = (set.sel / 4u) * 4u + i;
            set.trk[t].level = stepu(set.trk[t].level, e, 4, 0, 127);
            break;
        }
        case HP_SONG: {                  /* CURSOR, PATTERN, REPEATS, LENGTH */
            uint32_t c = ui.song_cur;
            if (i == 0u)
                ui.song_cur = (uint8_t)clamp((int32_t)ui.song_cur + e, 0,
                                             set.song_len < NCHAIN ? set.song_len : NCHAIN - 1);
            else if (i == 3u && (plat_buttons() >> B_SEL & 1u)) {   /* SEL held: right a copy in, left the entry out */
                ui.sel_used = 1;
                if (e > 0 && c < set.song_len)
                    idm_chain_insert(c, set.chain_pat[c], set.chain_rep[c]);
                else if (e < 0)
                    idm_chain_delete(c);
                if (ui.song_cur > set.song_len)
                    ui.song_cur = set.song_len;
            } else if (i == 3u) {
                set.song_len = stepu(set.song_len, e > 0 ? 1 : -1, 1, 0, NCHAIN);
                for (k = 0; k < NCHAIN; k++)     /* entries past the end start fresh */
                    if (k >= set.song_len)
                        set.chain_rep[k] = 1;
                if (ui.song_cur > set.song_len)
                    ui.song_cur = set.song_len;
                if (!set.song_len)
                    set.song_on = 0;
            } else if (c < set.song_len) {
                if (i == 1u)
                    set.chain_pat[c] = (uint8_t)(((int32_t)set.chain_pat[c] + e % NPAT + NPAT) % NPAT);
                else
                    set.chain_rep[c] = stepu(set.chain_rep[c], e, 1, 1, 16);
            }
            break;
        }
        default:
            if (i == 0u)
                set.rnd_depth = stepu(set.rnd_depth, e, 4, 0, 127);
            else if (i == 1u)
                set.rnd_what = stepu(set.rnd_what, e > 0 ? 1 : -1, 1, 0, 3);
            else if (i == 2u)
                set.rnd_who = stepu(set.rnd_who, e > 0 ? 1 : -1, 1, 0, 1);
            else
                set.drift = stepu(set.drift, e, 4, 0, 127);
            break;
        }
        break;
    case CTX_SEQ:
        if (ui.page[CTX_SEQ] == SP_PATTERN) {
            if (i == 0u) {               /* STEPS: the hits past the new count go */
                s->steps = stepu(s->steps, e, 1, 1, MAXSTEPS);
                s->hits &= idm_mask(s->steps);
                s->rot %= s->steps;
                for (k = s->steps; k < MAXSTEPS; k++) {
                    uint32_t f;
                    s->lock[k] = 0;
                    idm_step_free(s, k);
                    for (f = 0; f < NSF; f++)
                        s->st[k][f] = KNOB_FREE;
                    for (f = 0; f < 4u; f++)
                        s->sfx[k][f] = 0;
                }
            } else if (i == 1u) {        /* FILL: writes an even pattern of that many hits */
                uint32_t n = (uint32_t)clamp((int32_t)idm_count(s->hits) + e, 0, s->steps);
                s->hits = idm_turn(idm_euclid(n, s->steps), s->steps, s->rot);
            } else if (i == 2u) {        /* ROTATE: turns the pattern a step */
                idm_turn_trk(s, e);
                s->rot = (uint8_t)((((int32_t)s->rot + e) % (int32_t)s->steps + s->steps) % s->steps);
            } else
                s->warp = stepu(s->warp, e, 4, 0, 127);
        } else {
            if (i == 0u)
                s->speed = stepu(s->speed, e > 0 ? 1 : -1, 1, 0, NSPEED - 1);
            else if (i == 1u)
                s->arot = stepu(s->arot, e > 0 ? 1 : -1, 1, 0, 8);
            else if (i == 2u)
                s->chance = stepu(s->chance, e, 4, 0, 127);
            else
                s->snap = (uint8_t)(e > 0);
        }
        break;
    default:
        if (ui.page[CTX_EDIT] == EP_FX) {   /* FX: the track's sends, PAN and BITS, or a step's own */
            if (ui.step_edit >= 0) {
                uint32_t w = (uint32_t)ui.step_edit;
                int32_t v = idm_xf(s, w, i) + e * 2;
                s->sfx[w][i] = i == XF_PAN ? (uint8_t)(65 + clamp(v, -64, 63)) : (uint8_t)(1 + clamp(v, 0, 127));
            } else if (i == XF_PAN)
                s->pan = stepi(s->pan, e, 2, -64, 63);
            else {
                uint8_t *f[4] = {&s->snd_dly, &s->snd_rev, 0, &s->crush_bits};
                *f[i] = stepu(*f[i], e, 2, 0, 127);
            }
            ui.redraw = 1;
            break;
        }
        if (idm_sp(ui.page[CTX_EDIT]) < 0) {   /* TRIG, TIME: the track's values, or the step's own */
            idm_tt_turn(s, (ui.page[CTX_EDIT] - EP_TRIG) * 4u + i, e);
            break;
        }
        if (idm_eng(s)) {                /* (0.21) a track of sixteen: this page's four, the track's or the step's */
            uint32_t eng = idm_eng(s), p = EP_PAGE[eng][idm_sp(ui.page[CTX_EDIT])][i];
            if (p == EP_NONE)
                return;
            if (ui.step_edit >= 0) {
                uint32_t w = (uint32_t)ui.step_edit;
                if (s->lock[w]) {        /* (a step on a sound of its own: not this track's sixteen) */
                    app_say("ITS OWN SOUND", "PRESET");
                    return;
                }
                if (!idm_lock_set(s, w, p, idm_ep_click(eng, p, idm_ep_at(s, w, p), e))) {
                    app_say("FOUR A STEP", "SEL CLEARS");
                    return;
                }
                s->hits |= (uint16_t)(1u << w);
            } else
                s->ep[p] = (uint8_t)idm_ep_click(eng, p, s->ep[p], e);
            break;
        }
        if (ui.step_edit >= 0) {         /* a step's own knob: from what it plays now */
            uint32_t w = (uint32_t)ui.step_edit;
            uint8_t kn[4];
            idm_step_knobs(s, w, kn);
            s->sknob[w][i] = stepu(kn[i], e, 2, 0, 127);
            s->hits |= (uint16_t)(1u << w);   /* (a step with a sound of its own is a hit) */
        } else
            s->knob[i] = stepu(s->knob[i], e, 2, 0, 127);
        break;
    }
    set_dirty = 1;
    ui.knob_at = plat_ms();
    ui.knob_last = (int32_t)i;
    ui.redraw = 1;
}

/* PADS (0.20): PUNCH from a pad controller, on its own channel (PUNCH IN): pad 1 (the note learnt, C2 if none) and the
 * fifteen notes above are PUNCH's sixteen, each on while held, the keys' and the pads' together. SEL held, a pad: that
 * note is pad 1. Pressure (aftertouch, a pad's own or the channel's) plays LP, HP and CRUSH by hand while it comes:
 * the filter as far closed, the crush as deep, as the pad is pressed. */
static void idm_pads_in(uint32_t st, uint32_t n, uint32_t v)
{
    uint32_t base = set.pk_base ? set.pk_base : 36u, ty = st & 0xF0u, k = (n - base) & 0x7Fu, i;
    if (ty == 0x90u && v) {
        if (plat_buttons() >> B_SEL & 1u) {   /* SEL held: this pad is pad 1 */
            char b[12] = {'N', 'O', 'T', 'E', ' ', 0};
            set.pk_base = (uint8_t)n;
            ui.sel_used = 1;     /* (SEL let go after: not its own press) */
            set_dirty = 1;
            ui_num(b + 5, (int32_t)n, 1);
            app_say("PAD 1 LEARNT", b);
            return;
        }
        if (k < NPK) {
            punch_midi |= 1u << k;
            pk_pr[k] = 0;
        }
    } else if (ty == 0x80u || ty == 0x90u) {
        if (k < NPK) {
            punch_midi &= ~(1u << k);
            pk_pr[k] = 0;
        }
    } else if (ty == 0xA0u) {            /* a pad's own pressure */
        if (k < NPK && (punch_midi >> k & 1u))
            pk_pr[k] = (uint8_t)(v + 1u);
    } else if (ty == 0xD0u) {            /* the channel's: every pad held */
        for (i = 0; i < NPK; i++)
            if (punch_midi >> i & 1u)
                pk_pr[i] = (uint8_t)(n + 1u);
    }
    punch_held = punch_ui | punch_midi | punch_seq;
    ui.redraw = 1;
}

/* (0.36) MIDI clock in (GLO MIDI, K1 CLOCK: IN): another machine's clock plays PULSE. START from the top, CONTINUE,
 * STOP; its 24 a beat give the tempo (their spacing, smoothed) and the place: the bar PULSE should be at, each one,
 * and the clock sped up or slowed a little (8% at most) until it's there. No clock for half a second: its own tempo */
static uint32_t ext_last_t, ext_last_ms, ext_ticks, ext_ring[24], ext_n;   /* (the last 24 clocks' times: a beat) */
static float ext_dt;
static uint8_t ext_run;                  /* START seen: the clocks count bars */
static void idm_play_from_top(void)      /* PLAY from stopped: the bar's start, the song's */
{
    uint32_t e;
    bar_n = 0;
    bar_frac = 0.99999f;                 /* just before the gate: the first hits fire at once */
    song_started = 0;                    /* the song from its start, or from the cursor on the SONG page */
    for (e = 0; e < NTRACK; e++) {
        trk_prev[e] = 1;
        trk_rat[e].left = 0;
    }
    song_from = (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_SONG && ui.song_cur < set.song_len) ? ui.song_cur : 0u;
}
static uint32_t idm_midi_t24(void)       /* when the last MIDI message came (the simulator: its own clock) */
{
#ifdef PLAT_HOST
    return plat_ms() * 24000u;
#else
    return plat_midi_in_t24();
#endif
}
static void idm_clock_in(uint32_t st)    /* a real-time message, clock in on */
{
    uint32_t t = idm_midi_t24();
    if (st == 0xFAu || st == 0xFBu) {    /* START (from the top) / CONTINUE */
        if (st == 0xFAu) {
            idm_play_from_top();
            ext_ticks = 0;
        }
        ext_run = 1;
        ext_trim = 1.0f;
        playing = 1;
        app_say(st == 0xFAu ? "CLOCK IN: START" : "CLOCK IN: CONTINUE", "");
        ui.redraw = 1;
    } else if (st == 0xFCu) {            /* STOP */
        playing = 0;
        ext_run = 0;
        app_say("CLOCK IN: STOP", "");
        ui.redraw = 1;
    } else if (st == 0xF8u) {
        if (!ext_last_ms || plat_ms() - ext_last_ms >= 500u)
            ext_n = 0;                   /* (a clock after a gap: counting again) */
        if (ext_n >= 24u) {              /* a beat's clocks: the tempo from their span, smoothed a little */
            float dt = (float)(t - ext_ring[ext_n % 24u]) / 24.0f;
            ext_dt = ext_dt > 0.0f ? ext_dt + (dt - ext_dt) * 0.25f : dt;
            ext_bpm = fm_clampf(60.0f * 1e6f * (float)PLAT_TICKS_PER_US / 24.0f / ext_dt, 30.0f, 300.0f);
        }
        ext_ring[ext_n++ % 24u] = t;
        ext_last_t = t;
        ext_last_ms = plat_ms();
        if (ext_run && playing) {        /* the place: where the clocks say, against where PULSE is */
            float want = (float)ext_ticks / 96.0f, at = (float)bar_n - 1.0f + bar_frac, err = want - at;
            ext_ticks++;
            if (bar_n == 0u)             /* (the very first: it starts there) */
                err = 0.0f;
            ext_trim = 1.0f + fm_clampf(err * 4.0f, -0.08f, 0.08f);
        }
    }
}
static void idm_clock_in_watch(void)     /* (each frame) no clock lately: PULSE's own tempo again */
{
    if (ext_bpm > 0.0f && (set.clk_out != CLK_IN || plat_ms() - ext_last_ms > 500u)) {
        ext_bpm = 0.0f;
        ext_trim = 1.0f;
        ext_dt = 0.0f;
        ext_last_ms = 0;
        ext_n = 0;
    }
    if (ext_bpm > 0.0f) {                /* (the tempo shown, rounded) */
        uint8_t b = (uint8_t)clamp((int32_t)(ext_bpm + 0.5f), 60, 200);
        if (b != set.bpm) {
            set.bpm = b;
            ui.redraw = 1;
        }
    }
}

static void idm_midi_in(void)            /* MIDI notes in on the channel: C2 .. G2 play T1 .. T8, the rest the track */
{
    uint32_t pkt;
    int port;
    if (plat_usb_lost() && punch_midi) { /* (the controller gone: what its pads held, let go) */
        punch_midi = 0;
        punch_held = punch_ui | punch_seq;
    }
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = pkt >> 8 & 0xFFu, n = pkt >> 16 & 0x7Fu, v = pkt >> 24 & 0x7Fu;
        if (st >= 0xF8u && st <= 0xFCu) {   /* (0.36) real time: the clock in, if it's followed */
            if (set.clk_out == CLK_IN)
                idm_clock_in(st);
            continue;
        }
        if (set.pk_ch && st >= 0x80u && st < 0xF0u && (st & 15u) == set.pk_ch - 1u) {
            idm_pads_in(st, n, v);
            continue;
        }
        if (!set.ch_in || (st & 0xF0u) != 0x90u || !v || (st & 15u) != set.ch_in - 1u)
            continue;
        if (n >= 36u && n < 36u + NTRACK) {
            uint32_t t = n - 36u;
            const track_t *o = &set.trk[t];
            idm_hit_trk(t, o, MAXSTEPS, o->sound, (int32_t)o->note + (int32_t)set.tune - 12, (float)v / 127.0f, o->knob);
            env_trig[t] = 1;
            trk_pulse[t] = 1.0f;
        } else {
            const track_t *o = cur();
            idm_hit_trk(set.sel, o, MAXSTEPS, o->sound, (int32_t)o->note + (int32_t)set.tune - 12 + (int32_t)n - 60, (float)v / 127.0f, o->knob);
            env_trig[set.sel] = 1;
            trk_pulse[set.sel] = 1.0f;
        }
    }
}

/* (0.24) the PUNCH lane, REC on and playing: a PUNCH held (a key on the PUNCH page, a pad) written at the 16th
 * nearest its press, as long as it is held (at most the bar); what it covers that started inside, gone. SEL held:
 * the lane's steps passing erased. */
static uint8_t pk_rec;                   /* REC on */
static uint32_t pk_on, pk_from[NPK], pk_last[NPK];   /* the PUNCHes being written: the 16th each began on, the last
                                                      * written (since PLAY) */
/* (0.25) REC, playing: a PUNCH held (a key on the PUNCH page, a pad) written from the 16th nearest its press for as
 * long as it is held, into the song's track in song mode, else the pattern's lane (at most its bar); several at once.
 * SEL held: the steps passing erased. */
static void idm_pk_write(uint32_t m, uint32_t back, int on)   /* PUNCHes m, back 16ths ago (or ahead: ~0u, next) */
{
    float f = bar_frac * 16.0f;
    int32_t s16 = idm_song16(bar_frac);
    if (set.song_on && set.song_len) {
        int32_t at = back == ~0u ? s16 + 1 : s16 - (int32_t)back;
        if (s16 < 0 || at < 0 || at >= (int32_t)(SPK_BARS * 16u))
            return;
        spk[at] = (uint16_t)(on ? spk[at] | m : spk[at] & ~m);
        spk_dirty = 1;
    } else {
        idm_lane_put(&set.trk[0], ((uint32_t)f + (back == ~0u ? 1u : 16u - (back & 15u))) & 15u, m, on);
        set_dirty = 1;
    }
    ui.redraw = 1;
}
static void idm_pk_rec(void)
{
    uint32_t live = punch_ui | punch_midi, now, i, a;
    float f = bar_frac * 16.0f;
    pk_erase = 0;
    if (!pk_rec || !playing) {
        pk_on = 0;
        return;
    }
    now = bar_n * 16u + (uint32_t)f;
    if (plat_buttons() >> B_SEL & 1u) {  /* SEL held: erasing */
        idm_pk_write(0xFFFFu, 0, 0);
        pk_erase = 0xFFFFu;
        ui.sel_used = 1;
    }
    for (i = 0; i < NPK; i++) {
        uint32_t bit = 1u << i;
        if (!(live & bit)) {
            if ((pk_on & bit) && pk_last[i] + 1u == pk_from[i])   /* (let go before its 16th came: written there) */
                idm_pk_write(bit, ~0u, 1);
            pk_on &= ~bit;
            continue;
        }
        if (!(pk_on & bit)) {            /* pressed: from the nearest 16th */
            pk_on |= bit;
            pk_from[i] = now + (f - (float)(uint32_t)f >= 0.5f ? 1u : 0u);
            pk_last[i] = pk_from[i] - 1u;
        }
        for (a = pk_last[i] + 1u; a <= now; a++)   /* held: each 16th reached (a lane: at most its bar) */
            if (!(set.song_on && set.song_len) && a - pk_from[i] >= 16u)
                break;
            else
                idm_pk_write(bit, now - a, 1);
        if (now > pk_last[i])
            pk_last[i] = now;
    }
}

static void idm_input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    int selh = (int)(btn >> B_SEL & 1u), homeh = (int)(btn >> B_HOME & 1u);
    idm_edit_fix();
    touch_poll();
    keys = touch_keys();
    if (ui.step_held >= 0) {             /* SEQ: a step key let go toggles its hit, unless PRESET locked it */
        static const uint8_t WK[16] = PLAT_WHITE_KEYS;
        if (!(keys >> WK[ui.step_held] & 1u)) {
            if (!ui.step_locked && ui.ctx == CTX_SEQ && (uint32_t)ui.step_held < cur()->steps) {
                cur()->hits ^= (uint16_t)(1u << ui.step_held);
                set_dirty = 1;
            }
            ui.step_held = -1;
            ui.redraw = 1;
        }
    }
    if (ui.ctx == CTX_FX && ui.page[CTX_FX] == FP_PUNCH && !homeh) {   /* PUNCH: the white keys are its FX, held */
        uint32_t h = 0, was = punch_held;
        for (k = 0; k < NKEYS; k++) {
            int w = white_index(k);
            if ((keys >> k & 1u) && w >= 0 && w < (int)NPK)
                h |= 1u << w;
        }
        punch_ui = h;
        if (h != was)                    /* (none of them plays a note: the loop below is skipped) */
            ui.redraw = 1;
    } else
        punch_ui = 0;
    idm_pk_rec();
    punch_held = punch_ui | punch_midi | punch_seq;   /* (the keys', the pads', the lane's) */
    if (ui.ctx == CTX_LFO && ui.page[CTX_LFO] == 2u && !homeh && !selh) {   /* (0.30) GEN: the white keys CHOP the beat, held */
        uint32_t h = 0;
        for (k = 0; k < NKEYS; k++) {
            int w = white_index(k);
            if ((keys >> k & 1u) && w >= 0 && w < 16)
                h |= 1u << w;
        }
        if (idm_chop_keys(playing ? h : 0u))
            ui.redraw = 1;
    } else
        idm_chop_keys(0);
    for (k = 0; k < NKEYS && !(ui.ctx == CTX_FX && ui.page[CTX_FX] == FP_PUNCH && !homeh)
                && !(ui.ctx == CTX_LFO && ui.page[CTX_LFO] == 2u && !homeh && !selh); k++) {
        uint32_t bit = 1u << k;
        int w;
        if (!(keys & bit) || (ui.keys & bit))
            continue;
        w = white_index(k);
        if (ui.ctx == CTX_HELP && ui.page[CTX_HELP] == GP_SONGS && !homeh) {   /* SONGS: keys 1..3 LOAD, SAVE, CLEAR */
            if (w >= 0 && w < 3)
                idm_songs_key((uint32_t)w);
        } else if (ui.ctx == CTX_HELP && ui.page[CTX_HELP] == GP_USER && !homeh) {   /* (0.37.1) USER: LOAD, KEEP, CLEAR */
            if (w >= 0 && w < 3)
                idm_user_key((uint32_t)w);
        } else if (ui.ctx == CTX_HELP && ui.page[CTX_HELP] == GP_MIDI && !homeh) {   /* MIDI: key 1, the USB port */
            if (w == 0) {
                set.usb_host = (uint8_t)!set.usb_host;
                plat_usb_host(set.usb_host);
                set_dirty = 1;
                ui.redraw = 1;
            }
        } else if (homeh && w >= 0) {           /* HOME held: a pattern (SEL held too: the live one copied there) */
            char nm[3] = {(char)('A' + w / 4), (char)('1' + w % 4), 0};
            if (selh) {
                idm_copy_pattern((uint32_t)w);
                ui.sel_used = 1;
                app_say("COPIED TO", nm);
            } else if (!playing) {
                idm_load_pattern((uint32_t)w);
                app_say("PATTERN", nm);
            } else {
                pat_next = (int8_t)w;
                app_say("NEXT", nm);
            }
            set_dirty = 1;
        } else if (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_SONG && w >= 0) {   /* SONG: write into the chain */
            uint32_t c = ui.song_cur;
            if (c >= NCHAIN)
                c = NCHAIN - 1u;
            if (selh && c < set.song_len) {   /* SEL held: inserted before the cursor's entry */
                idm_chain_insert(c, (uint32_t)w, 1);
                ui.sel_used = 1;
            } else {
                set.chain_pat[c] = (uint8_t)w;
                if (c >= set.song_len) {
                    set.song_len = (uint8_t)(c + 1u);
                    set.chain_rep[c] = 1;
                }
            }
            ui.song_cur = (uint8_t)(c + 1u < NCHAIN ? c + 1u : c);
            set_dirty = 1;
            ui.redraw = 1;
        } else if (ui.ctx == CTX_LFO && ui.page[CTX_LFO] == 2u && selh && w >= 0 && w < (int)NPAT) {   /* (0.28) GEN: SEL held + a pattern key, printed there */
            char nm[3] = {(char)('A' + w / 4), (char)('1' + w % 4), 0};
            ui.sel_used = 1;
            app_say(idm_gen_print((uint32_t)w) ? "GEN PRINTED TO" : "NO GEN: COPIED TO", nm);
            ui.redraw = 1;
        } else if (ui.ctx == CTX_SEQ && w >= 0) {                   /* SEQ: the white keys are the steps (on release) */
            char nm[12] = {'S', 'T', 'E', 'P', ' ', 0, 0, 0, 0, 0, 0, 0};
            uint32_t q = (uint32_t)w + 1u, n = 5;
            if (q >= 10u)
                nm[n++] = '1';
            nm[n++] = (char)('0' + q % 10u);
            if ((uint32_t)w < cur()->steps && ui.step_held >= 0 && w != ui.step_held) {
                idm_step_copy(cur(), (uint32_t)ui.step_held);   /* (0.35) a step held, another tapped: a copy of it */
                idm_step_paste(cur(), (uint32_t)w);
                ui.step_locked = 1;
                set_dirty = 1;
                app_say("COPIED TO", nm);
                ui.redraw = 1;
            } else if ((uint32_t)w < cur()->steps && selh && ui.step_held < 0) {
                ui.sel_used = 1;                                  /* (0.35) SEL + a step: the copied step pasted */
                if (clip.ok) {
                    idm_step_paste(cur(), (uint32_t)w);
                    set_dirty = 1;
                    app_say("PASTED TO", nm);
                } else
                    app_say("NOTHING COPIED", "HOLD A STEP");
                ui.redraw = 1;
            } else if ((uint32_t)w < cur()->steps && ui.step_held < 0) {
                ui.step_held = (int8_t)w;
                ui.step_locked = 0;
                idm_step_copy(cur(), (uint32_t)w);                /* (0.35: a step held is a step copied) */
                ui.redraw = 1;
            }
        } else if (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_MIXER && w >= 0 && w < NTRACK) {
            if (selh) {
                set.trk[w].solo ^= 1u;   /* SEL held: solo */
                ui.sel_used = 1;
            } else
                set.trk[w].mute ^= 1u;
            set_dirty = 1;
            ui.redraw = 1;
        } else if (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_CHANCE) {
            idm_roll();
            app_say("ROLLED", WHAT_NAME[set.rnd_what]);
        } else
            idm_play(k, touch_vel(k));
    }
    {                                    /* GLO: a tap the help pages (again: back), held a second the visualizer */
        int gloh = (int)(btn >> B_GLO & 1u), was = (int)(ui.btn >> B_GLO & 1u);
        uint32_t now = plat_ms();
        if (gloh && !was) {
            ui.glo_at = now;
            ui.glo_used = (uint8_t)ui.viz;   /* (a press that leaves the visualizer opens nothing) */
        }
        if (gloh && !ui.viz && !ui.glo_used && now - ui.glo_at >= 900u) {
            ui.viz = 1;
            ui.glo_used = 1;
            ui.redraw = 1;
        }
        if (!gloh && was && !ui.glo_used) {
            if (ui.ctx == CTX_HELP)
                ui.ctx = ui.help_from;
            else {
                ui.help_from = ui.ctx;
                ui.ctx = CTX_HELP;
            }
            ui.step_edit = -1;
            ui.redraw = 1;
            if (ann_on())
                ann_say(PAGE_NAME[ui.ctx][ui.page[ui.ctx]], 0, ANN_NOW);
        }
    }
    if (!selh && (ui.btn >> B_SEL & 1u)) {   /* SEL let go: its own action, unless it was held for a combination */
        if (!ui.sel_used) {
            if (ui.ctx == CTX_EDIT && ui.step_edit >= 0) {   /* EDIT on a step: this page's own values cleared */
                uint32_t w = (uint32_t)ui.step_edit, f;
                int knobs = idm_step_owned(cur(), w) || cur()->slp[w][0] || cur()->slp[w][1];
                if (idm_sp(ui.page[CTX_EDIT]) >= 0) {   /* (0.31.1: its knobs; none left, then its own sound) */
                    if (knobs) {
                        idm_step_free(cur(), w);
                        cur()->slp[w][0] = cur()->slp[w][1] = 0;
                    } else
                        idm_step_unsound(cur(), w);
                }
                else if (ui.page[CTX_EDIT] == EP_FX)
                    for (f = 0; f < 4u; f++)
                        cur()->sfx[w][f] = 0;
                else
                    for (f = 0; f < 4u; f++)
                        cur()->st[w][(ui.page[CTX_EDIT] - EP_TRIG) * 4u + f] = KNOB_FREE;
                set_dirty = 1;
                app_say(idm_sp(ui.page[CTX_EDIT]) >= 0 ? (knobs ? "STEP KNOBS" : "STEP SOUND") : ui.page[CTX_EDIT] == EP_TRIG ? "STEP TRIG"
                        : ui.page[CTX_EDIT] == EP_FX ? "STEP FX" : "STEP TIME",
                        "CLEARED");
            } else if (ui.ctx == CTX_LFO && ui.page[CTX_LFO] == 2u) {   /* (0.27) GEN: SEL, a new register */
                gen_reg[set.sel] = (uint16_t)(idm_rand() | 1u);
                app_say("GEN", "NEW SEED");
            } else if (ui.ctx == CTX_LFO) {   /* LFO: SEL steps its MODE */
                track_t *s = cur();
                uint32_t j = ui.page[CTX_LFO] & 1u;
                static const char *const MN[NLMODE] = {"FREE", "RETRIG", "ONCE"};
                s->lfo[j].mode = (uint8_t)((s->lfo[j].mode + 1u) % NLMODE);
                set_dirty = 1;
                app_say("MODE", MN[s->lfo[j].mode]);
            } else if (ui.ctx == CTX_EDIT) {    /* EDIT: SEL solos the track */
                cur()->solo ^= 1u;
                app_say(cur()->solo ? "SOLO" : "SOLO OFF", "");
            } else if (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_CHANCE && undo_ok) {
                for (e = 0; e < NTRACK; e++)
                    set.trk[e] = undo_trk[e];
                undo_ok = 0;
                app_say("UNDONE", "");
            } else if (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_SONG) {   /* SONG: song mode on, off */
                set.song_on = (uint8_t)(!set.song_on && set.song_len);
                song_started = 0;
                set_dirty = 1;
                app_say("SONG", set.song_on ? "ON" : set.song_len ? "OFF" : "EMPTY");
            }
        }
        ui.sel_used = 0;
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (ui.viz) {                    /* the visualizer: any button leaves it, and does nothing else */
            ui.viz = 0;
            ui.redraw = 1;
            continue;
        }
        if (k == B_PLAY) {
            if (!playing) {
                idm_play_from_top();
                if (set.clk_out == 1u)
                    idm_midi_rt(0xFAu);  /* MIDI Start */
            }
            playing = (uint8_t)!playing;
            ext_run = 0;                 /* (0.36: PLAY by hand: clock in gives the tempo, not the place) */
            if (!playing && set.clk_out == 1u)
                idm_midi_rt(0xFCu);      /* MIDI Stop */
            app_say(playing ? "PLAY" : "STOP", "");
        } else if (k == B_SAVE && selh) {   /* (0.37) SEL + SAVE: the selected track's sound kept as a USER sound */
            int u = idm_usr_keep(cur());
            ui.sel_used = 1;
            if (u < 0)
                app_say("USER SOUNDS", "ALL 32 KEPT");
            else {
                int was = cur()->usr == (uint8_t)(u + 1);
                cur()->usr = (uint8_t)(u + 1);
                plat_store_save(OBJ_USER, ubank, sizeof ubank);
                app_say(was ? "USER SOUND UPDATED" : "USER SOUND KEPT", idm_tname(cur()));
                set_dirty = 1;
            }
            ui.redraw = 1;
        } else if (k == B_SAVE) {
            if (idm_save_all() == 0) {
                set_dirty = 0;
                app_say("SAVED", "");
            } else
                app_say("SAVE", "FAILED");
        } else if (k == B_HOME || k == B_SEQ || k == B_EDIT || k == B_ENV || k == B_LFO || k == B_FX) {
            if (k == B_EDIT && selh && (ui.step_edit >= 0 || (ui.ctx == CTX_SEQ && ui.step_held >= 0))) {
                int32_t w = ui.step_edit >= 0 ? ui.step_edit : ui.step_held;   /* (0.31.1) SEL + EDIT: the step wiped */
                char nm[8] = {'S', 'T', 'E', 'P', ' ', 0, 0, 0};
                idm_step_wipe(cur(), (uint32_t)w);
                ui.sel_used = 1;
                ui.step_locked = 1;      /* (its key let go doesn't toggle it) */
                set_dirty = 1;
                if (w >= 9) {            /* (no snprintf on the FM-1) */
                    nm[5] = '1';
                    nm[6] = (char)('0' + (w + 1) % 10);
                } else
                    nm[5] = (char)('1' + w);
                app_say(nm, "WIPED");
                ui.redraw = 1;
                continue;
            }
            if (k == B_EDIT && ui.ctx == CTX_SEQ && ui.step_held >= 0) {   /* a step held: EDIT that step's sound */
                ui.step_edit = ui.step_held;
                ui.step_locked = 1;      /* (its key let go doesn't toggle it) */
            } else
                ui.step_edit = -1;
            ui.ctx = k == B_HOME ? CTX_HOME : k == B_SEQ ? CTX_SEQ : k == B_ENV ? CTX_ENV : k == B_LFO ? CTX_LFO
                   : k == B_FX ? CTX_FX : CTX_EDIT;
            ui.knob_last = -1;
            ui.redraw = 1;
            if (ann_on())
                ann_say(PAGE_NAME[ui.ctx][ui.page[ui.ctx]], 0, ANN_NOW);
        } else if (k == B_SEL) {
            ui.sel_used = 0;
        } else if (k == B_REC) {         /* (0.24) REC: the PUNCH lane recording (SEL + REC: the lane cleared) */
            if (selh) {                  /* (song mode: the song's track; else the pattern's lane) */
                uint32_t i;
                if (set.song_on && set.song_len) {
                    for (i = 0; i < SPK_BARS * 16u; i++)
                        spk[i] = 0;
                    spk_dirty = 1;
                } else
                    for (i = 0; i < 32u; i++)
                        set.trk[0].pkb[i] = 0;
                ui.sel_used = 1;
                set_dirty = 1;
                app_say(set.song_on && set.song_len ? "SONG PUNCH" : "PUNCH LANE", "CLEARED");
            } else {
                pk_rec = (uint8_t)!pk_rec;
                pk_on = 0;
                app_say("PUNCH REC", !pk_rec ? "OFF" : set.song_on && set.song_len ? "OVER THE SONG" : "TO THE LANE");
            }
            ui.redraw = 1;
        } else if (k == B_OCTDN || k == B_OCTUP) {   /* (0.35) OCT DN: UNDO the last edit; OCT UP: REDO it */
            if (idm_undo(k == B_OCTUP))
                app_say(k == B_OCTUP ? "REDONE" : "UNDONE", "");
            else
                app_say(k == B_OCTUP ? "NOTHING TO REDO" : "NOTHING TO UNDO", "");
            ui.redraw = 1;
        } else if (k == B_ARP) {         /* (0.27) ARP: GEN, the selected track's (the LFO pages' third) */
            ui.ctx = CTX_LFO;
            ui.page[CTX_LFO] = 2;
            ui.step_edit = -1;
            ui.redraw = 1;
        }
    }
    if ((e = plat_enc(EN_SELECT)) != 0) {
        uint32_t n = NPAGE[ui.ctx];
        if (ui.ctx == CTX_EDIT) {        /* (its pages in their order: a track of sixteen has more SOUND pages) */
            uint8_t o[NEDIT];
            int32_t at = 0, m = (int32_t)idm_edit_order(o);
            while (at < m - 1 && o[at] != ui.page[CTX_EDIT])
                at++;
            ui.page[CTX_EDIT] = o[((at + e % m) % m + m) % m];
        } else
            ui.page[ui.ctx] = (uint8_t)(((int32_t)ui.page[ui.ctx] + e % (int32_t)n + (int32_t)n) % (int32_t)n);
        ui.knob_last = -1;
        ui.redraw = 1;
        if (ann_on())
            ann_say(PAGE_NAME[ui.ctx][ui.page[ui.ctx]], 0, ANN_NOW);
    }
    if ((e = plat_enc(EN_ALGO)) != 0) {
        char t[4] = {'T', 0, 0, 0};
        set.sel = (uint8_t)(((int32_t)set.sel + e % NTRACK + NTRACK) % NTRACK);
        ui.step_edit = -1;               /* (another track: its own sound) */
        t[1] = (char)('1' + set.sel);
        ui.knob_last = -1;
        app_say(t, idm_tname(cur()));
    }
    if ((e = plat_enc(EN_PRESET)) != 0) {    /* PRESET: the track's sound (SEL held: a family), shown a moment */
        track_t *s = cur();
        int32_t at, to;
        if ((ui.ctx == CTX_SEQ && ui.step_held >= 0) || (ui.ctx == CTX_EDIT && ui.step_edit >= 0)) {
            uint32_t w = (uint32_t)(ui.ctx == CTX_EDIT ? ui.step_edit : ui.step_held);   /* a step: lock a sound to it */
            at = s->lock[w] ? (int32_t)s->lock[w] - 1 : (int32_t)s->sound;
            to = selh ? ((at / FAMSIZE + e) % NFAMILY + NFAMILY) % NFAMILY * FAMSIZE
                      : ((at + e) % (int32_t)NSOUND + (int32_t)NSOUND) % (int32_t)NSOUND;
            s->lock[w] = to == (int32_t)s->sound ? 0u : (uint8_t)(to + 1);   /* back to its own: no lock */
            idm_step_free(s, w);         /* (its own knobs meant the sound it had) */
            s->hits |= (uint16_t)(1u << w);                                 /* a lock is a hit */
            ui.step_locked = 1;
            ui.overlay_step = (int32_t)w;   /* (shown a moment, as the track's sound is: the step's, by name) */
            ui.overlay_until = plat_ms() + 900u;
            if (selh)
                ui.sel_used = 1;
            if (ann_on())
                ann_say(SOUND[to].name, 0, ANN_NOW);
        } else {
            int32_t first = idm_usr_next(-1, 1), last = idm_usr_next((int32_t)NUSER, -1), u = -1;
            at = (int32_t)s->sound;
            if (idm_usr_ok(s)) {         /* (0.37) on a user sound: the next kept, past the ends the bank's */
                u = selh ? -1 : idm_usr_next((int32_t)s->usr - 1, e > 0 ? 1 : -1);
                to = e > 0 ? 0 : (int32_t)NSOUND - 1;
                if (selh)
                    ui.sel_used = 1;
            } else if (selh) {           /* SEL held: the first sound of the next (or last) family; USER after the last */
                int32_t f = at / (int32_t)FAMSIZE + e;
                to = ((f % (int32_t)NFAMILY) + (int32_t)NFAMILY) % (int32_t)NFAMILY * (int32_t)FAMSIZE;
                if (first >= 0 && (f >= (int32_t)NFAMILY || f < 0))
                    u = first;
                ui.sel_used = 1;
            } else {
                to = at + e;
                if (first >= 0 && (to >= (int32_t)NSOUND || to < 0))
                    u = e > 0 ? first : last;
                to = ((to % (int32_t)NSOUND) + (int32_t)NSOUND) % (int32_t)NSOUND;
            }
            if (u >= 0)
                idm_usr_apply(s, (uint32_t)u);
            else
                idm_set_sound(s, (uint32_t)to);
            ui.overlay_step = -1;
            ui.overlay_until = plat_ms() + 900u;
            if (ann_on())
                ann_say(idm_tname(s), 0, ANN_NOW);
        }
        set_dirty = 1;
        ui.redraw = 1;
    }
    for (k = EN_K1; k <= EN_K4; k++)
        if ((e = plat_enc((int)k)) != 0)
            idm_knob(k - EN_K1, e);
    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1;
    ui.keys = keys;
    ui.btn = btn;
    plat_glow(1);
    {                                    /* LEDs: SEQ shows the hits on the white keys; the mixer the tracks heard */
        static const uint8_t WK[16] = PLAT_WHITE_KEYS;
        uint32_t lk = keys;
        if (ui.ctx == CTX_SEQ)
            for (k = 0; k < cur()->steps; k++)
                if (cur()->hits >> k & 1u)
                    lk |= 1u << WK[k];
        if (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_MIXER)
            for (k = 0; k < NTRACK; k++)
                if (idm_audible(k))
                    lk |= 1u << WK[k];
        if ((btn >> B_HOME & 1u) || (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_SONG))
            lk = keys | 1u << WK[set.pat];   /* the pattern playing */
        plat_leds(btn | (playing ? 1u << B_PLAY : 0u) | (set_dirty ? 1u << B_SAVE : 0u)
                      | (ui.ctx == CTX_HOME ? 1u << B_HOME : ui.ctx == CTX_SEQ ? 1u << B_SEQ : 1u << B_EDIT),
                  lk);
    }
}

void app_input_only(void) { idm_input(); }

/* ================================================================ the screens === */
static int lit(uint32_t i) { return (int32_t)i == ui.knob_last && plat_ms() - ui.knob_at < 600u; }

static void idm_header(void)
{
    char t[8];
    uint32_t i, n = NPAGE[ui.ctx];
    static const char *const CTX[NCTX] = {"HOME", "SEQ", "EDIT", "GLO", "ENV", "LFO", "FX"};
    ui_text(8, 7, 1, IDM_ROLE, K_CYAN);
    if (ui.ctx == CTX_FX && ui.page[CTX_FX] != FP_SEND)   /* (the bus: every track's) */
        ui_text(44, 7, 1, "FX", K_MID);
    else if (ui.ctx == CTX_HOME || ui.ctx == CTX_HELP)
        ui_text(44, 7, 1, CTX[ui.ctx], K_MID);
    else {
        char tt[3] = {'T', (char)('1' + set.sel), 0};
        ui_text(44, 7, 1, tt, trk_col(set.sel));
    }
    {
        uint32_t at = ui.page[ui.ctx];
        const char *pn = PAGE_NAME[ui.ctx][ui.page[ui.ctx]];
        if (ui.ctx == CTX_EDIT) {        /* (its pages in their order; a track of sixteen: its SOUND pages by name) */
            uint8_t o[NEDIT];
            int32_t sp = idm_sp(ui.page[CTX_EDIT]);
            n = idm_edit_order(o);
            for (at = 0; at + 1u < n && o[at] != ui.page[CTX_EDIT]; at++)
                ;
            if (sp >= 0 && idm_eng(cur()))
                pn = EP_PAGE_NAME[idm_eng(cur())][sp];
        }
        ui_text(ui.ctx == CTX_HOME || ui.ctx == CTX_HELP ? 74 : 62, 7, 1, pn, K_INK);
        if (ui.ctx == CTX_EDIT && cur()->solo)
            ui_text(124, 7, 1, "SOLO", K_AMBER);
        if (pk_rec)                      /* (0.24) the PUNCH lane recording */
            ui_text(ui.ctx == CTX_EDIT ? 104 : 118, 7, 1, "REC", K_RED);
        for (i = 0; i < n && n > 1u; i++)
            cv_rect((n > 6u ? 136 : 146) + (n > 6u ? 4 : 5) * (int32_t)i, 9, n > 6u ? 2 : 3, 3, i == at ? K_INK : K_DIM);
    }
    {                                    /* the pattern playing, and the one queued */
        char pn[6] = {(char)('A' + set.pat / 4u), (char)('1' + set.pat % 4u), 0, 0, 0, 0};
        if (pat_next >= 0) {
            pn[2] = '>';
            pn[3] = (char)('A' + pat_next / 4);
            pn[4] = (char)('1' + pat_next % 4);
        }
        ui_text_r(206, 7, 1, pn, pat_next >= 0 ? K_AMBER : set.song_on ? K_CYAN : K_MID);
    }
    ui_num(t, set.bpm, 3);
    ui_text_r(232, 7, 1, t, playing ? K_AMBER : K_MID);
    cv_rect(8, 19, 224, 1, K_FAINT);
    if (plat_ms() < ui.msg_until) {
        cv_rect(0, 0, 240, 19, K_BG);
        ui_text(8, 7, 1, ui.msg[0], K_INK);
        ui_text(8 + ui_text_w(ui.msg[0], 1) + 8, 7, 1, ui.msg[1], K_AMBER);
    }
}

/* a sound's form: its family's one shape (the same for every sound in it); a hit swells it */
static void idm_sound_form(uint32_t snd, const uint8_t *knob, int32_t x, int32_t y, float r, float pu, uint16_t ink, uint16_t echo)
{
    const family_t *f = bank_family(snd);
    (void)knob;
    f->form(x, y, r, f->look, pu, ink, echo);
}

/* a colour's two shades for a form: lit from the top left, deep at the bottom right; a hit lights it white */
static void idm_shades(uint16_t col, float pulse, uint16_t *light, uint16_t *deep)
{
    *light = fx_mix(fx_mix(col, RGB(255, 250, 235), 0.55f), K_INK, pulse > 0.3f ? pulse * 0.8f : 0.0f);
    *deep = fx_mix(col, RGB(20, 0, 30), 0.62f - (pulse > 0.3f ? pulse * 0.3f : 0.0f));
    fx_mid = col;                        /* the gradient passes through the pure colour */
}

static void idm_form(uint32_t t, int32_t x, int32_t y, float r, uint16_t col)   /* a track's sound's form */
{
    const track_t *s = &set.trk[t];
    float pu = trk_pulse[t];
    uint16_t a, b;
    idm_shades(col, pu, &a, &b);
    idm_sound_form(s->sound, s->knob, x, y, r, pu, a, b);
}

/* the orbits: a ring a track, outer T1 .. inner T8, each turning past the gate at the bottom.
 * focus >= 0: that track in its colour, the rest dimmed. scale: the map's size. */
static void idm_orbits(int32_t cx, int32_t cy, float scale, int32_t focus)
{
    static const int32_t R[NTRACK] = {94, 84, 74, 64, 54, 44, 34, 24};
    int32_t t;
    uint32_t k;
    cv_line(cx, cy, cx, cy + (int32_t)(100.0f * scale), K_DIM);        /* the gate */
    ui_disc(cx, cy + (int32_t)(100.0f * scale), (int32_t)(3.0f * scale) + 1, K_INK);
    for (t = 0; t < NTRACK; t++) {
        float r = (float)R[t] * scale, ph = trk_phase[t];
        int dim = focus >= 0 && t != focus, sel = t == (int32_t)set.sel && focus < 0;
        uint16_t col = idm_audible((uint32_t)t) ? trk_col((uint32_t)t) : K_DIM;
        ui_circle(cx, cy, (int32_t)r, sel ? K_CYAN : K_CYAN_DIM);
        for (k = 0; k < trk_steps[t]; k++) {   /* (the ring as it plays: the LFOs on STEPS and FILL) */
            int32_t x, y;
            float a = idm_step_at((uint32_t)t, k) - ph + 0.5f;  /* 0.5: the gate is at the bottom */
            int hit = trk_hitsnow[t] >> k & 1u, flash = hit && trk_last[t] == (int8_t)k && trk_pulse[t] > 0.4f;
            ui_polar(cx, cy, r, a, &x, &y);
            if (hit)
                ui_disc(x, y, flash ? (int32_t)(4.0f * scale) + 1 : (int32_t)((sel || focus == t ? 3.0f : 2.0f) * scale),
                        flash ? K_INK : dim ? K_DIM : col);
            else if (!dim)
                cv_pset(x, y, sel || focus == t ? K_MID : K_DIM);
        }
    }
}

static void idm_corner(int32_t x, int32_t y, int right, uint32_t i, const char *name, const char *val)
{
    uint16_t a = lit(i) ? K_AMBER : K_INK, b = lit(i) ? K_INK : K_MID;
    if (right) {
        ui_text_r(x, y, 1, name, b);
        ui_text_r(x, y + 11, 1, val, a);
    } else {
        ui_text(x, y, 1, name, b);
        ui_text(x, y + 11, 1, val, a);
    }
}

static void idm_scpy(char *d, const char *s) { while ((*d++ = *s++) != 0) ; }   /* (no libc strings on the device) */
static void idm_pct(char *t, uint32_t v) /* 0..127 as 0..100% */
{
    uint32_t n;
    ui_num(t, (int32_t)((v * 100u + 63u) / 127u), 1);
    for (n = 0; t[n]; n++)
        ;
    t[n] = '%';
    t[n + 1] = 0;
}

static void idm_signed(char *t, int32_t v)
{
    if (v > 0) {
        t[0] = '+';
        ui_num(t + 1, v, 1);
    } else
        ui_num(t, v, 1);
}

static void idm_db(char *t, int32_t v)   /* (0.34.1) an EQ gain (-63..63) in dB: tenths under 2 dB, so never "0" unless flat */
{
    int32_t d10 = (v * 120 + (v > 0 ? 31 : -31)) / 63, a = d10 < 0 ? -d10 : d10, n = 0;
    if (!v) {
        t[0] = '0';
        t[1] = 0;
        return;
    }
    if (a >= 20) {
        idm_signed(t, (v * 12 + (v > 0 ? 31 : -31)) / 63);
        return;
    }
    if (!a)
        a = 1;                           /* (the smallest step still says it's on) */
    t[n++] = v > 0 ? '+' : '-';
    t[n++] = (char)('0' + a / 10);
    t[n++] = '.';
    t[n++] = (char)('0' + a % 10);
    t[n] = 0;
}

static void idm_home_orbits(void)
{
    char a[8], b[8], c[8], d[8];
    idm_orbits(120, 124, 1.0f, -1);
    {                                    /* the selected track at the centre */
        char tt[3] = {'T', (char)('1' + set.sel), 0};
        ui_text_c(120, 121, 1, tt, trk_col(set.sel));
    }
    idm_pct(a, set.density);
    idm_signed(b, ((int32_t)set.groove - 64) * 100 / 64);
    idm_pct(c, set.mutate);
    idm_pct(d, set.cutoff);
    idm_corner(8, 26, 0, 0, "DENSITY", a);
    idm_corner(232, 26, 1, 1, "GROOVE", b);
    idm_corner(8, 214, 0, 2, "MUTATE", c);
    idm_corner(232, 214, 1, 3, "FILTER", d);
}

static void idm_quadrant(int32_t x, int32_t y, uint32_t i, const char *name, const char *val, float v)
{
    int l = lit(i);
    ui_gauge(x + 56, y + 52, 36, v, l ? K_INK : K_CYAN, K_DIM);
    ui_text_c(x + 56, y + 44, 3, val, l ? K_AMBER : K_INK);
    ui_text_c(x + 56, y + 94, 1, name, l ? K_INK : K_MID);
}

static void idm_home_clock(void)
{
    char a[8], b[8], c[8], d[8];
    ui_num(a, set.bpm, 3);
    idm_pct(b, set.swing);
    idm_signed(c, (int32_t)set.tune - 12);
    idm_pct(d, set.volume);
    cv_rect(120, 26, 1, 206, K_FAINT);
    cv_rect(8, 128, 224, 1, K_FAINT);
    idm_quadrant(4, 24, 0, "TEMPO", a, ((float)set.bpm - 60.0f) / 140.0f);
    idm_quadrant(124, 24, 1, "SWING", b, (float)set.swing / 127.0f);
    idm_quadrant(4, 130, 2, "TUNE", c, (float)set.tune / 24.0f);
    idm_quadrant(124, 130, 3, "VOLUME", d, (float)set.volume / 127.0f);
    {                                    /* how busy the sound is (the audio's share of the processor) */
        char t[10] = {'C', 'P', 'U', ' ', 0, 0, 0, 0, 0, 0};
        uint32_t pc = plat_cpu_pct();
        ui_num(t + 4, (int32_t)pc, 1);
        for (pc = 4; t[pc]; pc++)
            ;
        t[pc] = '%';
        cv_rect(92, 124, 56, 9, K_BG);
        ui_text_c(120, 125, 1, t, plat_cpu_pct() > 80u ? K_RED : K_DIM);
    }
}

static void idm_home_mixer(void)
{
    static float hold[NTRACK];           /* (0.31.1) each meter's peak, held a moment, then falling */
    static uint32_t held_at[NTRACK];
    uint32_t bank = set.sel / 4u, i, d, now = plat_ms();
    for (i = 0; i < 4u; i++) {
        uint32_t t = bank * 4u + i;
        const track_t *s = &set.trk[t];
        int32_t x = 12 + 56 * (int32_t)i;
        uint16_t col = trk_col(t);
        char v[8], tt[3] = {'T', (char)('1' + t), 0};
        if (t == set.sel)
            ui_brackets(x - 6, 26, 52, 172, 6, K_CYAN);
        ui_text(x, 32, 1, tt, col);
        ui_text(x, 44, 1, idm_tname(s), K_MID);
        {                                /* (0.31.1) the meter: 14 dots, 36 dB (2.6 dB a dot), lit by what the track plays;
                                          * the LEVEL as dim dots and a tick; the peak a white dot, held a second */
            float pk = trk_peak[t], db = pk > 0.0001f ? 6.0206f * fm_log2f(pk) : -99.0f;
            int32_t lit_n = (int32_t)((db + 36.0f) / 36.0f * 14.0f + 0.5f), lv = 0, hd;
            if (pk >= hold[t]) {
                hold[t] = pk;
                held_at[t] = now;
            } else if (now - held_at[t] > 1000u)
                hold[t] *= 0.85f;
            hd = hold[t] > 0.0001f ? (int32_t)((6.0206f * fm_log2f(hold[t]) + 36.0f) / 36.0f * 14.0f + 0.5f) - 1 : -1;
            for (d = 0; d < 14u; d++) {
                int on = (int32_t)d * 9 < (int32_t)s->level;
                if (on)
                    lv = (int32_t)d;
                ui_disc(x + 20, 178 - 8 * (int32_t)d, 3,
                        (int32_t)d < lit_n ? (d >= 12u ? K_RED : col) : (int32_t)d == hd && hd >= lit_n ? K_INK : on ? K_DIM : K_FAINT);
            }
            cv_rect(x + 9, 178 - 8 * lv, 5, 1, lit(i) ? K_AMBER : K_MID);   /* (the LEVEL's tick) */
        }
        ui_num(v, s->level, 3);
        ui_text_c(x + 20, 190, 1, v, lit(i) ? K_AMBER : K_INK);
        if (s->solo)
            ui_text_c(x + 20, 58, 1, "SOLO", K_AMBER);
        else if (s->mute)
            ui_text_c(x + 20, 58, 1, "MUTE", K_RED);
    }
    for (i = 0; i < NTRACK; i++) {       /* all eight: heard or not */
        int32_t x = 8 + 28 * (int32_t)i;
        cv_rect(x, 210, 22, 8, idm_audible(i) ? trk_col(i) : K_FAINT);
        if (i / 4u == bank)
            cv_rect(x, 220, 22, 1, K_INK);
    }
    ui_text(8, 228, 1, "KEYS MUTE  SEL+KEY SOLO", K_DIM);
}

static void idm_home_chance(void)
{
    char a[8], d[8], who[20];
    const char *names[4] = {"DEPTH", "WHAT", "WHO", "DRIFT"}, *vals[4];
    uint32_t i;
    idm_pct(a, set.rnd_depth);
    idm_pct(d, set.drift);
    vals[0] = a;
    vals[1] = WHAT_NAME[set.rnd_what];
    vals[2] = set.rnd_who ? "ALL" : "TRACK";
    vals[3] = d;
    for (i = 0; i < 4u; i++) {
        int32_t x = 8 + 58 * (int32_t)i;
        ui_text(x, 28, 1, names[i], lit(i) ? K_INK : K_MID);
        ui_text(x, 40, 1, vals[i], lit(i) ? K_AMBER : K_INK);
    }
    cv_rect(8, 54, 224, 1, K_FAINT);
    /* what a roll will do, as a sentence */
    ui_text(8, 68, 2, "A KEY ROLLS", K_INK);
    ui_text(8, 92, 2, set.rnd_what == 3u ? "EVERYTHING" : set.rnd_what == 0u ? "THE SOUND" : set.rnd_what == 1u ? "THE HITS" : "THE STEPS", K_AMBER);
    if (set.rnd_who) {
        ui_text(8, 116, 2, "OF ALL 8", K_INK);
    } else {
        who[0] = 'O';
        who[1] = 'F';
        who[2] = ' ';
        who[3] = 'T';
        who[4] = (char)('1' + set.sel);
        who[5] = 0;
        ui_text(8, 116, 2, who, trk_col(set.sel));
        ui_text(76, 116, 2, idm_tname(cur()), trk_col(set.sel));
    }
    ui_text(8, 140, 2, "BY", K_INK);
    ui_text(44, 140, 2, a, K_AMBER);
    ui_text(8, 172, 1, set.drift ? "DRIFT: SOUNDS WANDER EACH BAR" : "DRIFT OFF: SOUNDS STAY PUT", set.drift ? K_INK : K_DIM);
    ui_text(8, 196, 1, "SEL UNDOES THE LAST ROLL", undo_ok ? K_INK : K_DIM);
}

static void idm_gauge4(const char *const *names, const char *const *vals, const float *v, uint16_t col);

/* SONG: the 16 patterns (a cell each: which tracks have hits, in their colours), then the chain */
static void idm_home_song(void)
{
    uint32_t i, t;
    char a[6], b[6], c[6], d[6];
    const char *names[4] = {"CURSOR", "PATTERN", "REPEATS", "LENGTH"}, *vals[4] = {a, b, c, d};
    for (i = 0; i < NPAT; i++) {         /* the grid: A..D down, 1..4 across */
        int32_t x = 10 + 56 * (int32_t)(i % 4u), y = 26 + 22 * (int32_t)(i / 4u);
        const track_t *tr = i == set.pat ? set.trk : pat[i];
        char nm[3] = {(char)('A' + i / 4u), (char)('1' + i % 4u), 0};
        int now = i == set.pat, next = pat_next == (int8_t)i;
        cv_rect(x, y, 50, 18, now ? K_CYAN_DIM : K_FAINT);
        if (next)
            ui_brackets(x - 1, y - 1, 52, 20, 4, K_AMBER);
        ui_text(x + 4, y + 6, 1, nm, now ? K_INK : K_MID);
        for (t = 0; t < NTRACK; t++)     /* the tracks with hits */
            cv_rect(x + 20 + 3 * (int32_t)t, y + 5, 2, 8, tr[t].hits ? trk_col(t) : K_DIM);
    }
    cv_rect(8, 118, 224, 1, K_FAINT);
    ui_text(8, 124, 1, "CHAIN", K_MID);
    ui_text_r(232, 124, 1, set.song_on ? "SONG ON" : "SONG OFF: SEL", set.song_on ? K_AMBER : K_DIM);
    ui_text(44, 124, 1, (plat_buttons() >> B_SEL & 1u) ? "KEY INS  K4 +/-" : "KEY WRITES", K_DIM);
    {                                    /* the chain: entries in a row, scrolled to the cursor */
        int follow = set.song_on && playing && plat_ms() - ui.knob_at > 2000u;   /* playing: the view follows */
        uint32_t at = follow ? song_pos : ui.song_cur;
        int32_t first = at > 3u ? (int32_t)at - 3 : 0, j;
        for (j = 0; j < 6; j++) {
            int32_t e = first + j, x = 8 + 38 * j;
            if (e > (int32_t)set.song_len || e >= NCHAIN)
                break;
            if (e == (int32_t)set.song_len) {   /* past the end: where a key adds */
                ui_text(x + 6, 144, 1, "+", e == (int32_t)ui.song_cur ? K_INK : K_DIM);
            } else {
                char nm[3] = {(char)('A' + set.chain_pat[e] / 4u), (char)('1' + set.chain_pat[e] % 4u), 0}, r[4] = {'X', 0, 0, 0};
                int on = set.song_on && playing && e == (int32_t)song_pos;
                ui_text(x + 4, 140, 2, nm, on ? K_AMBER : K_INK);
                ui_num(r + 1, set.chain_rep[e], 1);
                ui_text(x + 6, 158, 1, r, K_MID);
                if (on)                  /* how far through its repeats */
                    cv_rect(x + 2, 168, (30 * ((int32_t)song_rep + 1)) / (int32_t)set.chain_rep[e], 2, K_AMBER);
            }
            if (e == (int32_t)ui.song_cur)
                ui_brackets(x, 136, 34, 36, 4, K_CYAN);
        }
    }
    ui_num(a, ui.song_cur + 1u, 2);
    if (ui.song_cur < set.song_len) {
        b[0] = (char)('A' + set.chain_pat[ui.song_cur] / 4u);
        b[1] = (char)('1' + set.chain_pat[ui.song_cur] % 4u);
        b[2] = 0;
        c[0] = 'X';
        ui_num(c + 1, set.chain_rep[ui.song_cur], 1);
    } else {
        b[0] = '-';
        b[1] = 0;
        c[0] = '-';
        c[1] = 0;
    }
    ui_num(d, set.song_len, 2);
    {
        float v[4];
        v[0] = set.song_len ? (float)ui.song_cur / (float)set.song_len : 0.0f;
        v[1] = ui.song_cur < set.song_len ? (float)set.chain_pat[ui.song_cur] / 15.0f : 0.0f;
        v[2] = ui.song_cur < set.song_len ? (float)(set.chain_rep[ui.song_cur] - 1u) / 15.0f : 0.0f;
        v[3] = (float)set.song_len / (float)NCHAIN;
        idm_gauge4(names, vals, v, K_CYAN);
    }
}

/* SEQ: the track's ring, large, its steps numbered, the gate below */
static void idm_big_ring(int32_t cx, int32_t cy, int32_t r)
{
    const track_t *s = cur();
    uint16_t col = trk_col(set.sel);
    float ph = trk_phase[set.sel];
    uint32_t k;
    cv_line(cx, cy, cx, cy + r + 10, K_DIM);
    ui_disc(cx, cy + r + 10, 3, K_INK);
    ui_circle(cx, cy, r, K_CYAN_DIM);
    for (k = 0; k < trk_steps[set.sel]; k++) {
        int32_t x, y, nx, ny;
        float a = idm_step_at(set.sel, k) - ph + 0.5f;
        int hit = trk_hitsnow[set.sel] >> k & 1u, flash = hit && trk_last[set.sel] == (int8_t)k && trk_pulse[set.sel] > 0.4f;
        char n[4];
        ui_polar(cx, cy, (float)r, a, &x, &y);
        ui_polar(cx, cy, (float)r + 11.0f, a, &nx, &ny);
        if (hit) {
            cv_line(cx, cy, x, y, K_FAINT);
            ui_disc(x, y, flash ? 7 : 5, flash ? K_INK : col);
            if (s->lock[k])              /* a locked step: ringed */
                ui_circle(x, y, 8, K_INK);
            if (idm_step_owned(s, k) || idm_sf_owned(s, k))   /* a step with values of its own: a dot at its heart */
                cv_rect(x - 1, y - 1, 3, 3, K_AMBER);
        } else
            ui_circle(x, y, 3, K_DIM);
        if ((int32_t)k == ui.step_held || (ui.ctx == CTX_EDIT && (int32_t)k == ui.step_edit))   /* held, or edited */
            ui_brackets(x - 11, y - 11, 22, 22, 4, K_AMBER);
        ui_num(n, (int32_t)k + 1, 1);
        ui_text_c(nx, ny - 3, 1, n, hit ? K_INK : K_DIM);
    }
    idm_form(set.sel, cx, cy, 16.0f, col);
}

static void idm_gauge4(const char *const *names, const char *const *vals, const float *v, uint16_t col)
{
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        int32_t gx = 32 + 58 * (int32_t)i;
        int l = lit(i);
        if (!names[i][0])                /* (a knob the page doesn't use) */
            continue;
        ui_gauge(gx, 200, 18, v[i], l ? K_INK : col, K_DIM);
        ui_text_c(gx, 197, 1, vals[i], l ? K_AMBER : K_INK);
        ui_text_c(gx, 225, 1, names[i], l ? K_INK : K_MID);
    }
}

static void idm_seq_pattern(void)
{
    const track_t *s = cur();
    char a[8], b[8], c[8], d[8];
    const char *names[4] = {"STEPS", "FILL", "ROTATE", "WARP"}, *vals[4] = {a, b, c, d};
    float v[4];
    uint32_t n = trk_steps[set.sel] ? trk_steps[set.sel] : s->steps, hn = idm_count(trk_hitsnow[set.sel]);
    uint32_t wp = idm_mod7(s->warp, lfo_mod[set.sel][LD_WARP], 64.0f, 0, 127);   /* (as they play: the LFOs on them) */
    idm_big_ring(120, 96, 60);
    ui_num(a, (int32_t)n, 2);
    ui_num(b, (int32_t)hn, 2);
    ui_num(c, s->rot, 2);
    idm_signed(d, ((int32_t)wp - 64) * 100 / 64);
    v[0] = (float)n / 16.0f;
    v[1] = (float)hn / (float)n;
    v[2] = s->steps > 1u ? (float)s->rot / (float)(s->steps - 1u) : 0.0f;
    v[3] = (float)wp / 127.0f;
    if (ui.step_held >= 0) {             /* a step held: what it plays, and how to change it */
        uint32_t w = (uint32_t)ui.step_held, lk = s->lock[w];
        char st[8] = {'S', 'T', 'E', 'P', ' ', 0, 0, 0};
        ui_num(st + 5, (int32_t)w + 1, 1);
        ui_text(8, 26, 1, st, K_AMBER);
        ui_text(50, 26, 1, lk ? SOUND[lk - 1u].name : idm_tname(s), lk ? K_INK : trk_col(set.sel));
        ui_text_r(232, 26, 1, lk ? "LOCKED" : "PRESET LOCKS", lk ? K_AMBER : K_DIM);
    } else {
        ui_text(8, 26, 1, idm_tname(s), trk_col(set.sel));
        ui_text_r(232, 26, 1, "KEYS = STEPS", K_DIM);
    }
    idm_gauge4(names, vals, v, trk_col(set.sel));
}

static void idm_seq_motion(void)
{
    const track_t *s = cur();
    char b[8], c[8], line[28];
    const char *names[4] = {"SPEED", "TURN", "CHANCE", "SNAP"}, *vals[4];
    float v[4];
    uint32_t sp = trk_speed[set.sel], q = SPEED_Q[sp], p = SPEED_P[sp], n;   /* (SPEED as it plays) */
    idm_big_ring(120, 96, 60);
    idm_signed(b, (int32_t)s->arot - 4);
    idm_pct(c, s->chance);
    vals[0] = SPEED_NAME[sp];
    vals[1] = b;
    vals[2] = c;
    vals[3] = s->snap ? "ON" : "OFF";
    v[0] = (float)sp / (float)(NSPEED - 1);
    v[1] = (float)s->arot / 8.0f;
    v[2] = (float)s->chance / 127.0f;
    v[3] = s->snap ? 1.0f : 0.0f;
    /* what the speed means, in words */
    ui_num(line, (int32_t)p, 1);
    for (n = 0; line[n]; n++)
        ;
    {
        const char *w = p == 1u ? " TURN IN " : " TURNS IN ";
        while (*w)
            line[n++] = *w++;
        ui_num(line + n, (int32_t)q, 1);
        while (line[n])
            n++;
        w = q == 1u ? " BAR" : " BARS";
        while (*w)
            line[n++] = *w++;
        line[n] = 0;
    }
    ui_text(8, 26, 1, line, K_INK);
    if (s->arot != 4u)
        ui_text_r(232, 26, 1, "SHIFTS EACH TURN", K_MID);
    idm_gauge4(names, vals, v, trk_col(set.sel));
}

static void idm_big_ring(int32_t cx, int32_t cy, int32_t r);

/* EDIT on one step: its sound (a locked one, or the track's), its knobs; a knob of its own amber, a free one as its
 * sound has it */
static void idm_edit_step(void)
{
    const track_t *s = cur();
    uint32_t w = (uint32_t)ui.step_edit, i;
    uint8_t kn[4];
    uint32_t snd = idm_step_knobs(s, w, kn);
    const engine_t *en = bank_engine(snd);
    char a[4][8], st[12] = {'S', 'T', 'E', 'P', ' ', 0, 0, 0, 0, 0, 0, 0};
    const char *vals[4] = {a[0], a[1], a[2], a[3]};
    float v[4];
    idm_big_ring(58, 90, 36);            /* the track's ring, this step bracketed */
    ui_num(st + 5, (int32_t)w + 1, 2);
    ui_text(8, 26, 1, st, K_AMBER);
    ui_text(8, 146, 1, s->lock[w] ? "ITS OWN SOUND" : "THE TRACK'S SOUND", K_MID);
    ui_text(8, 158, 1, "SEL CLEARS", K_DIM);
    ui_brackets(120, 28, 112, 112, 8, K_AMBER);
    fx_ramp = &bank_family(snd)->ramp;
    idm_sound_form(snd, kn, 176, 84, 42.0f, trk_pulse[set.sel], K_INK, K_BG);
    fx_ramp = 0;
    ui_text(126, 146, 1, idm_sname(s, snd), trk_col(set.sel));
    ui_text_r(232, 146, 1, en->name, K_MID);
    ui_text(126, 158, 1, bank_family(snd)->name, K_DIM);
    for (i = 0; i < 4u; i++) {
        ui_num(a[i], kn[i], 3);
        v[i] = (float)kn[i] / 127.0f;
    }
    idm_gauge4(en->knob, vals, v, K_MID);
    for (i = 0; i < 4u; i++)             /* the step's own knobs: marked */
        if (s->sknob[w][i] != KNOB_FREE)
            cv_rect(32 + 58 * (int32_t)i - 9, 234, 19, 2, K_AMBER);
}

static void idm_note_name(char *t, int32_t n)   /* MIDI note n as C4 (60), C#4 ... */
{
    static const char *const NM[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    const char *a = NM[((n % 12) + 12) % 12];
    int32_t o = n / 12 - 1, i = 0;
    while (*a)
        t[i++] = *a++;
    if (o < 0) {
        t[i++] = '-';
        o = -o;
    }
    t[i++] = (char)('0' + o % 10);
    t[i] = 0;
}

/* EDIT's FX page: the track's DLY and REV sends, PAN and BITS (the FX button's, ENV's), or a step's own: they take
 * over from that hit until the next (a step's not set: the track's, shown as they are) */
static void idm_edit_xf(void)
{
    const track_t *s = cur();
    int step = ui.step_edit >= 0;
    uint32_t w = step ? (uint32_t)ui.step_edit : 0u, i;
    uint16_t col = trk_col(set.sel);
    char a[4][10];
    const char *vals[4] = {a[0], a[1], a[2], a[3]};
    static const char *const NAMES[4] = {"DLY SND", "REV SND", "PAN", "BITS"};
    float v[4];
    int32_t xv[4], bits, px;
    uint32_t snd = step ? (s->lock[w] ? s->lock[w] - 1u : s->sound) : s->sound;
    for (i = 0; i < 4u; i++)
        xv[i] = idm_xf(s, w, i);
    if (step) {
        char st[12] = {'S', 'T', 'E', 'P', ' ', 0, 0, 0, 0, 0, 0, 0};
        idm_big_ring(58, 90, 36);
        ui_num(st + 5, (int32_t)w + 1, 2);
        ui_text(8, 26, 1, st, K_AMBER);
        ui_text(8, 146, 1, idm_sname(s, snd), col);
        ui_text(8, 158, 1, "SEL CLEARS", K_DIM);
    } else {
        idm_orbits(58, 82, 0.5f, (int32_t)set.sel);
        ui_text(8, 146, 1, idm_sname(s, snd), col);
        ui_text(8, 158, 1, "THE WHOLE TRACK", K_DIM);
    }
    ui_brackets(120, 28, 112, 112, 8, step ? K_AMBER : K_CYAN_DIM);
    /* the right: the two sends as bars, PAN on a line, BITS as steps */
    cv_rect(134, 40, 16, 60, K_FAINT);
    cv_rect(158, 40, 16, 60, K_FAINT);
    cv_rect(134, 100 - xv[0] * 60 / 127, 16, xv[0] * 60 / 127, col);
    cv_rect(158, 100 - xv[1] * 60 / 127, 16, xv[1] * 60 / 127, col);
    ui_text_c(142, 104, 1, "D", K_DIM);
    ui_text_c(166, 104, 1, "R", K_DIM);
    bits = xv[3] ? (int32_t)(15.5f - (float)xv[3] / 127.0f * 13.0f) : 16;
    for (i = 0; i < 5u; i++) {           /* BITS: fewer, coarser stairs */
        int32_t hgt = xv[3] ? 4 + (int32_t)i * (16 - bits) * 3 / 4 : 4 + (int32_t)i * 2;
        cv_rect(186 + 8 * (int32_t)i, 100 - hgt, 7, hgt, xv[3] ? col : K_FAINT);
    }
    cv_rect(134, 124, 88, 1, K_DIM);
    cv_rect(178, 119, 1, 11, K_MID);
    px = 178 + xv[2] * 44 / 64;
    cv_rect(px - 2, 120, 5, 9, xv[2] ? K_AMBER : col);
    for (i = 0; i < 2u; i++)
        if (xv[i])
            idm_pct(a[i], (uint32_t)xv[i]);
        else
            idm_scpy(a[i], "OFF");
    if (xv[2] == 0)
        idm_scpy(a[2], "C");
    else {
        a[2][0] = xv[2] < 0 ? 'L' : 'R';
        ui_num(a[2] + 1, (xv[2] < 0 ? -xv[2] : xv[2]) * 100 / 64, 1);
    }
    if (xv[3])
        ui_num(a[3], bits, 1);
    else
        idm_scpy(a[3], "OFF");
    v[0] = (float)xv[0] / 127.0f;
    v[1] = (float)xv[1] / 127.0f;
    v[2] = ((float)xv[2] + 64.0f) / 127.0f;
    v[3] = (float)xv[3] / 127.0f;
    idm_gauge4(NAMES, vals, v, step ? K_MID : col);
    if (step)
        for (i = 0; i < 4u; i++)
            if (s->sfx[w][i])
                cv_rect(32 + 58 * (int32_t)i - 9, 234, 19, 2, K_AMBER);
}

/* EDIT's TRIG and TIME pages: the track's values (plain EDIT) or a step's own (a step held, then EDIT): a step's value
 * not set follows the track's, and shows as it plays; its own are marked amber */
static void idm_edit_tt(uint32_t page)
{
    const track_t *s = cur();
    int step = ui.step_edit >= 0;
    uint32_t w = step ? (uint32_t)ui.step_edit : 0u, f0 = (page - EP_TRIG) * 4u, i, n;
    uint16_t col = trk_col(set.sel);
    char a[4][10];
    const char *vals[4] = {a[0], a[1], a[2], a[3]};
    static const char *const NAMES[2][4] = {{"PITCH", "VOLUME", "CHANCE", "RATCHET"}, {"CONDITION", "OFFSET", "TRIGGER", "RAMP"}};
    float v[4];
    int32_t sv[4], note;
    uint32_t snd = step ? (s->lock[w] ? s->lock[w] - 1u : s->sound) : s->sound;
    for (i = 0; i < 4u; i++)
        sv[i] = idm_sf(s, w, f0 + i);
    if (!step && page == EP_TRIG) {      /* the track's: as they play, an LFO's sweep showing */
        const volatile float *lm = lfo_mod[set.sel];
        sv[0] = 0;
        sv[1] = clamp((int32_t)((float)sv[1] * fm_clampf(1.0f + lm[LD_VOL], 0.0f, 2.0f) + 0.5f), 0, 127);
        sv[2] = idm_mod7(sv[2], lm[LD_CHANCE], 127.0f, 0, 127);
    }
    note = step ? idm_step_note(s, w, snd) : (int32_t)s->note + idm_round(lfo_mod[set.sel][LD_PITCH] * 12.0f);
    if (step) {                          /* the left: the step on its ring, or the track's place on the map */
        char st[12] = {'S', 'T', 'E', 'P', ' ', 0, 0, 0, 0, 0, 0, 0};
        idm_big_ring(58, 90, 36);
        ui_num(st + 5, (int32_t)w + 1, 2);
        ui_text(8, 26, 1, st, K_AMBER);
        ui_text(8, 146, 1, idm_sname(s, snd), col);
        ui_text(8, 158, 1, "SEL CLEARS", K_DIM);
    } else {
        idm_orbits(58, 82, 0.5f, (int32_t)set.sel);
        ui_text(8, 146, 1, idm_sname(s, snd), col);
        ui_text(8, 158, 1, "THE WHOLE TRACK", K_DIM);
    }
    ui_brackets(120, 28, 112, 112, 8, step ? K_AMBER : K_CYAN_DIM);
    if (page == EP_TRIG) {               /* the right: the note, and the ratchet's hits as bars (their volumes) */
        char nn[6];
        float r = ((float)idm_sf(s, w, SF_RAMP) - 64.0f) / 64.0f;
        n = (uint32_t)sv[3];
        idm_note_name(nn, note);
        ui_text_c(176, 44, 3, nn, K_INK);
        for (i = 0; i < n; i++) {
            int32_t bw = 88 / (int32_t)n, h = (int32_t)(34.0f * idm_ramp(r, i, n) * (float)sv[1] / 127.0f) + 2;
            cv_rect(132 + (int32_t)i * bw, 128 - h, bw - 2, h, col);
        }
        idm_note_name(a[0], note);       /* PITCH reads as the note it plays */
        ui_num(a[1], sv[1], 3);
        ui_num(a[2], sv[2] * 100 / 127, 3);
        a[3][0] = 'X';
        ui_num(a[3] + 1, sv[3], 1);
        v[0] = step ? (float)(sv[0] + 24) / 48.0f : (float)(note - SOUND[s->sound].note + 24) / 48.0f;
        v[1] = (float)sv[1] / 127.0f;
        v[2] = (float)sv[2] / 127.0f;
        v[3] = (float)(sv[3] - 1) / 7.0f;
    } else {                             /* the condition, the offset on a line, the track it triggers */
        int32_t off = sv[1] - 64, mx = 176 + off * 40 / 64;
        ui_text_c(176, 46, 2, COND_NAME[sv[0]], K_INK);
        cv_rect(132, 96, 88, 1, K_DIM);
        cv_rect(176, 90, 1, 13, K_MID);
        cv_rect(mx - 2, 92, 5, 9, off ? K_AMBER : col);
        ui_text(132, 106, 1, "EARLY", K_DIM);
        ui_text_r(220, 106, 1, "LATE", K_DIM);
        if (sv[2]) {                     /* (0.33: > T3 plays it too; CUTS T3 stops it) */
            uint32_t o = ((uint32_t)sv[2] - 1u) % NTRACK;
            char tt[9] = {'>', ' ', 'T', (char)('1' + o), 0, 0, 0, 0, 0};
            if (sv[2] > NTRACK) {
                tt[0] = 'C', tt[1] = 'U', tt[2] = 'T', tt[3] = 'S', tt[4] = ' ', tt[5] = 'T', tt[6] = (char)('1' + o);
            }
            ui_text_c(176, 122, 1, tt, sv[2] > NTRACK ? K_RED : trk_col(o));
        }
        ui_text_c(176, 34, 1, "PLAYS", K_DIM);
        for (i = 0; i < 10u; i++)
            a[0][i] = COND_NAME[sv[0]][i] && i < 7u ? COND_NAME[sv[0]][i] : 0;
        a[0][7] = 0;
        idm_signed(a[1], off * 100 / 64);
        if (sv[2] > NTRACK) {
            a[2][0] = 'C', a[2][1] = 'U', a[2][2] = 'T', a[2][3] = (char)('1' + sv[2] - 1 - NTRACK), a[2][4] = 0;
        } else if (sv[2]) {
            a[2][0] = 'T';
            a[2][1] = (char)('0' + sv[2]);
            a[2][2] = 0;
        } else {
            a[2][0] = '-';
            a[2][1] = '-';
            a[2][2] = 0;
        }
        idm_signed(a[3], (sv[3] - 64) * 100 / 64);
        v[0] = (float)sv[0] / (float)(NCOND - 1);
        v[1] = (float)sv[1] / 127.0f;
        v[2] = (float)sv[2] / (float)(2 * NTRACK);
        v[3] = (float)sv[3] / 127.0f;
    }
    idm_gauge4(NAMES[page - EP_TRIG], vals, v, step ? K_MID : col);
    if (step)                            /* the step's own values: marked */
        for (i = 0; i < 4u; i++)
            if (s->st[w][f0 + i] != KNOB_FREE)
                cv_rect(32 + 58 * (int32_t)i - 9, 234, 19, 2, K_AMBER);
}

/* EDIT: the sound, beside the map with this track lit */
/* EDIT's SOUND pages on a track of sixteen (0.21): the page's four, as they play (the LFOs' sweep shows), or a step's
 * (its own marked); the form, the sound it started from, the engine */
static void idm_edit_ep(void)
{
    const track_t *s = cur();
    uint32_t eng = idm_eng(s), sp = (uint32_t)idm_sp(ui.page[CTX_EDIT]), i, w = ui.step_edit >= 0 ? (uint32_t)ui.step_edit : MAXSTEPS;
    uint16_t col = w < MAXSTEPS ? K_AMBER : trk_col(set.sel);
    char a[4][8];
    const char *names[4], *vals[4] = {a[0], a[1], a[2], a[3]};
    float v[4];
    uint8_t ep[16], kn[4];
    idm_ep_play(set.sel, s, w, ep);
    if (w < MAXSTEPS && s->lock[w]) {    /* (a step on a sound of its own: that sound's, as it plays; another engine's: none) */
        if (bank_eng(s->lock[w] - 1u) == eng)
            bank_ep_of(s->lock[w] - 1u, ep);
        else
            eng = ENG_CLASSIC + NENG;    /* (no page of this engine's: blank) */
    }
    if (w < MAXSTEPS) {
        char st[12] = {'S', 'T', 'E', 'P', ' ', 0, 0, 0, 0, 0, 0, 0};
        idm_big_ring(58, 90, 36);
        ui_num(st + 5, (int32_t)w + 1, 2);
        ui_text(8, 26, 1, st, K_AMBER);
        ui_text(8, 146, 1, s->lock[w] ? "PRESET: ITS SOUND" : "FOUR OF ITS OWN", K_MID);
        ui_text(8, 158, 1, "SEL CLEARS", K_DIM);
    } else {
        idm_orbits(58, 82, 0.5f, (int32_t)set.sel);
        ui_text(8, 146, 1, EP_PAGE_NAME[eng][sp], K_MID);
        ui_text(8, 158, 1, "SELECT: THE PAGES", K_DIM);
    }
    ui_brackets(120, 28, 112, 112, 8, w < MAXSTEPS ? K_AMBER : K_CYAN_DIM);
    {                                    /* the sound this plays: a step's own (PRESET), or the track's */
        uint32_t snd = w < MAXSTEPS && s->lock[w] ? s->lock[w] - 1u : s->sound;
        if (snd == s->sound)
            bank_ep_knobs(snd, ep, kn);
        else
            for (i = 0; i < 4u; i++)
                kn[i] = SOUND[snd].knob[i];
        fx_ramp = &bank_family(snd)->ramp;
        idm_sound_form(snd, kn, 176, 84, 42.0f, trk_pulse[set.sel], K_INK, K_BG);
        fx_ramp = 0;
        ui_text(126, 146, 1, idm_sname(s, snd), snd != s->sound ? K_AMBER : trk_col(set.sel));
        ui_text_r(232, 146, 1, bank_engine(snd)->name, K_MID);
        ui_text(126, 158, 1, bank_family(snd)->name, K_DIM);
        if (snd != s->sound)
            ui_text_r(232, 158, 1, "LOCKED", K_AMBER);
    }
    for (i = 0; i < 4u; i++) {
        uint32_t p = eng < NENG ? EP_PAGE[eng][sp][i] : EP_NONE;
        if (p == EP_NONE) {
            names[i] = "";
            a[i][0] = 0;
            v[i] = 0.0f;
            continue;
        }
        names[i] = EP_NAME[eng][p];
        bank_ep_text(eng, p, ep[p], a[i]);
        v[i] = (float)ep[p] / 127.0f;
    }
    idm_gauge4(names, vals, v, w < MAXSTEPS ? K_MID : col);
    for (i = 0; i < 4u && w < MAXSTEPS && eng < NENG && !s->lock[w]; i++)   /* the step's own: marked */
        if (EP_PAGE[eng][sp][i] != EP_NONE && idm_lock_of(s, w, EP_PAGE[eng][sp][i]) >= 0)
            cv_rect(32 + 58 * (int32_t)i - 9, 234, 19, 2, K_AMBER);
}

static void idm_edit_sound(void)
{
    const track_t *s = cur();
    const engine_t *en = bank_engine(s->sound);
    uint16_t col = trk_col(set.sel);
    char a[4][8], line[24];
    const char *vals[4] = {a[0], a[1], a[2], a[3]};
    float v[4];
    uint32_t i, n;
    uint8_t kn[4];
    idm_orbits(58, 82, 0.5f, (int32_t)set.sel);
    ui_num(line, s->steps, 1);
    for (n = 0; line[n]; n++)
        ;
    {
        const char *w = " STEPS  ";
        while (*w)
            line[n++] = *w++;
        ui_num(line + n, (int32_t)idm_count(s->hits), 1);
        while (line[n])
            n++;
        w = " HITS";
        while (*w)
            line[n++] = *w++;
        line[n] = 0;
    }
    ui_text(8, 146, 1, line, K_MID);
    ui_brackets(120, 28, 112, 112, 8, K_CYAN_DIM);
    fx_ramp = &bank_family(s->sound)->ramp;   /* EDIT: the form in its family's own gradient */
    for (i = 0; i < 4u; i++)             /* the knobs as they play: an LFO's sweep shows */
        kn[i] = idm_mod7(s->knob[i], lfo_mod[set.sel][LD_K1 + i], 64.0f, 0, 127);
    idm_sound_form(s->sound, kn, 176, 84, 42.0f, trk_pulse[set.sel], K_INK, K_BG);
    fx_ramp = 0;
    ui_text(126, 146, 1, idm_tname(s), col);
    ui_text_r(232, 146, 1, en->name, K_MID);
    ui_text(126, 158, 1, bank_family(s->sound)->name, K_DIM);
    for (i = 0; i < 4u; i++) {
        ui_num(a[i], kn[i], 3);
        v[i] = (float)kn[i] / 127.0f;
    }
    idm_gauge4(en->knob, vals, v, col);
}

/* PRESET: the new sound, the way EDIT draws it: black, white type, the form in its family's gradient */
static void idm_overlay(void)
{
    const track_t *s = cur();
    int32_t w = ui.overlay_step >= 0 && ui.overlay_step < (int32_t)MAXSTEPS ? ui.overlay_step : -1;
    uint32_t snd = w >= 0 && s->lock[w] ? s->lock[w] - 1u : s->sound, fam = snd / FAMSIZE, in = snd % FAMSIZE, i;
    uint8_t kn[4];
    char tt[3] = {'T', (char)('1' + set.sel), 0}, fn[16] = {'F', 'A', 'M', 'I', 'L', 'Y', ' ', 0};
    cv_rect(0, 20, 240, 220, RGB(0, 0, 0));
    cv_rect(14, 30, 212, 2, trk_col(set.sel));             /* the track's colour, a line along the top */
    ui_brackets(14, 38, 212, 186, 8, K_DIM);
    ui_text(24, 46, 2, tt, K_INK);
    if (w >= 0) {                        /* a step's: which, and whether it is its own or the track's */
        char st[12] = {'S', 'T', 'E', 'P', ' ', 0, 0, 0, 0, 0, 0, 0};
        ui_num(st + 5, w + 1, 2);
        ui_text(56, 46, 1, st, K_AMBER);
        ui_text(56, 58, 1, s->lock[w] ? "ITS OWN" : "THE TRACK'S", s->lock[w] ? K_AMBER : K_DIM);
    }
    ui_num(fn + 7, (int32_t)fam + 1, 1);   /* (two digits past nine) */
    i = fam + 1u >= 10u ? 9u : 8u;
    fn[i] = '/';
    ui_num(fn + i + 1u, NFAMILY, 1);
    ui_text_r(216, 48, 1, fn, K_MID);
    fx_ramp = &FAMILY[fam].ramp;
    if (snd == s->sound && bank_eng(snd))
        bank_ep_knobs(snd, s->ep, kn);
    else
        for (i = 0; i < 4u; i++)
            kn[i] = snd == s->sound ? s->knob[i] : SOUND[snd].knob[i];
    idm_sound_form(snd, kn, 120, 108, 46.0f, 0.0f, K_INK, K_BG);
    fx_ramp = 0;
    ui_text_c(120, 166, 3, idm_sname(s, snd), K_INK);
    if (snd == s->sound && idm_usr_ok(s)) {   /* (0.37) a USER sound: its slot, and what it was made from */
        char un[24] = {'U', 'S', 'E', 'R', ' ', 0};
        uint32_t q = 5, j;
        ui_num(un + 5, s->usr, 1);
        while (un[q])
            q++;
        un[q++] = ' ';
        un[q++] = '(';
        for (j = 0; SOUND[snd].name[j] && q < sizeof un - 2u; j++)
            un[q++] = SOUND[snd].name[j];
        un[q++] = ')';
        un[q] = 0;
        ui_text_c(120, 194, 1, un, K_AMBER);
    } else
        ui_text_c(120, 194, 1, FAMILY[fam].name, K_MID);
    for (i = 0; i < FAMSIZE; i++) {      /* the family's eight, this one filled */
        int32_t x = 120 - 42 + 12 * (int32_t)i;
        if (i == in)
            cv_rect(x - 3, 208, 7, 7, K_INK);
        else
            cv_rect(x - 1, 210, 3, 3, K_DIM);
    }
}

static void idm_splash(uint32_t t)
{
    uint32_t i;
    (void)t;
    ui_brackets(20, 20, 200, 200, 14, K_CYAN_DIM);
    for (i = 0; i < 8u; i++) {           /* the first eight families' forms */
        fx_ramp = &FAMILY[i].ramp;
        FAMILY[i].form(48 + 48 * (int32_t)(i & 3u), 66 + 44 * (int32_t)(i >> 2), 15.0f, FAMILY[i].look, 0.0f, K_INK, K_BG);
        fx_ramp = 0;
    }
    ui_title(120, 156, 2, IDM_ROLE, 1);
    ui_text_c(120, 186, 1, IDM_VERSION, K_DIM);
}

/* HELP: the controls, a page a subject; each line a control (white) and what it does (grey) */
static const char *const HELP[NHELP][10] = {
    {"SELECT|TURNS THE PAGE", "ALGO|PICKS THE TRACK", "PRESET|PICKS ITS SOUND", "K1-K4|WHAT THE PAGE SHOWS",
     "HOME|THE WHOLE MACHINE", "SEQ|THE TRACK'S PATTERN", "EDIT|THE TRACK'S SOUND", "PLAY|START, STOP",
     "SAVE|KEEPS EVERYTHING", "OCT- OCT+|UNDO, REDO THE LAST EDIT"},
    {"PRESET|NEXT SOUND, BY FAMILY", "SEL+PRESET|JUMP A WHOLE FAMILY", "EDIT|SOUND: KNOBS (FM LAB: PAGES)",
     "|TRIG: PITCH VOLUME CHANCE", "|  RATCHET (A KEY: PITCH)", "|TIME: CONDITION OFFSET", "|  TRIGGER RAMP",
     "EDIT, SEL|SOLO THE TRACK", "SEL+SAVE|KEEP IT AS A USER SOUND", "GLO USER|NAME, LOAD, CLEAR THEM"},
    {"KEY|TOGGLES A STEP", "HOLD KEY|+PRESET: LOCK A SOUND", "HOLD KEY|+EDIT: EDIT THAT STEP",
     "|SOUND, TRIG, TIME: ITS OWN", "|SEL CLEARS, SEL+EDIT WIPES", "HOLD KEY|+KEY: COPY IT THERE",
     "SEL+KEY|PASTE THE STEP HELD LAST", "RING|A STEP ON ANOTHER SOUND", "DOT|A STEP WITH ITS OWN"},
    {"HOLD HOME|+KEY: NEXT PATTERN", "|16 KEYS: A1 TO D4", "|SWITCHES AT THE BAR'S END",
     "SEL+HOME|+KEY: COPY THIS ONE THERE", "TOP RIGHT|A1 PLAYING, A1>B2 NEXT", "SAVE|KEEPS ALL 16",
     "GLO SONGS|INIT, 3 DEMOS, 8 SONGS", "|KEYS 1 2 3 LOAD SAVE CLEAR", "|K2 ROLLS A NAME, K3 K4 SPELL", 0},
    {"KEY|WRITES AT THE CURSOR", "SEL+KEY|INSERTS AT THE CURSOR", "K1  K2|CURSOR, PATTERN", "K3  K4|REPEATS, LENGTH",
     "SEL+K4|RIGHT COPIES, LEFT CUTS", "SEL|SONG MODE ON, OFF", "PLAY|RUNS THE CHAIN, LOOPED",
     "|ON THE SONG PAGE: FROM", "|THE CURSOR", 0},
    {"AMP|ATTACK, HOLD, DECAY", "|DECAY OFF: THE SOUND'S OWN", "|ENV>FILT: OPENS THE FILTER", "FILTER|LP HP BP, CUTOFF, RESO",
     "|DRIVE: INTO A SOFT CLIP", "EQ|LOW, MID, HIGH: 12 DB (ALL 0: OFF)", "|MID FREQ: WHERE THE MID IS", "PAN|PAN, WIDTH (0%: MONO)",
     "|THE TRACK'S, PER PATTERN"},
    {"LFO 1, 2|TWO A TRACK (SELECT)", "SHAPE|SINE TRI SAW SQ S+H DRIFT", "RATE|16 BARS TO 1/32, OR HZ",
     "DEST|SOUND, ENV, EQ, PAN, RING", "SEL|MODE: FREE, RETRIG, ONCE", "ARP|GEN: LOCK LENGTH DEST RANGE",
     "GEN DEST|ORDER: GEN PICKS THE STEP", "GEN KEYS|CHOP: HOLD 1, PLAY FROM IT", "|HOLD 2+, LOOP BETWEEN",
     "SEL+KEY|GEN PRINTED TO A PATTERN"},
    {"SEND|THE TRACK'S: INTO THE", "|DELAY, THE REVERB, CRUSH", "DELAY|TIME, FEEDBACK, TONE,", "|SPREAD (PING-PONG)",
     "REVERB|SIZE, DECAY, DAMP, DLY>REV", "PUNCH|HOLD WHITE KEYS: REPEATS,", "|STOP LP HP CRUSH THROW WASH",
     "|REVRS GATE OCTS WOBBL ROLL", "EDIT FX|A STEP'S OWN SENDS, PAN", "REC|PUNCH LANE (SONG MODE: SONG)"},
};

static void idm_help(void)
{
    uint32_t i, p = ui.page[CTX_HELP] - GP_HELP;
    static const char *const WHERE[NHELP] = {"EVERYWHERE", "PRESET, EDIT, HOME", "IN SEQ", "FROM ANY PAGE",
                                             "HOME, ITS LAST PAGE", "THE ENV BUTTON", "THE LFO BUTTON",
                                             "THE FX BUTTON"};
    ui_text(8, 26, 1, WHERE[p], K_CYAN);
    for (i = 0; i < 10u && HELP[p][i]; i++) {
        const char *l = HELP[p][i];
        char key[12];
        uint32_t n = 0;
        while (l[n] && l[n] != '|' && n < 11u) {
            key[n] = l[n];
            n++;
        }
        key[n] = 0;
        ui_text(8, 44 + 16 * (int32_t)i, 1, key, K_INK);
        ui_text(72, 44 + 16 * (int32_t)i, 1, l + n + (l[n] == '|'), K_MID);
    }
    cv_rect(8, 214, 224, 1, K_FAINT);
    ui_text(8, 222, 1, "SELECT: NEXT PAGE", K_DIM);
    ui_text_r(232, 222, 1, "GLO: BACK", K_DIM);
}

/* the visualizer (GLO held): the tracks' icons, each in its family's gradient, around a turning ring; a hit swells
 * its icon, throws a ripple in its track's colour and puts it large at the centre. Any button leaves. */
static void idm_viz(void)
{
    float rot = ((float)(bar_n % 4u) + bar_frac) * 0.25f, best = 0.0f;
    uint32_t t, top = set.sel;
    cv_rect(0, 0, 240, 240, RGB(0, 0, 0));
    for (t = 0; t < NTRACK; t++)
        if (trk_pulse[t] > best) {
            best = trk_pulse[t];
            top = t;
        }
    for (t = 0; t < NTRACK; t++) {       /* the ring */
        const track_t *s = &set.trk[t];
        float a = rot + (float)t / 8.0f, p = trk_pulse[t];
        int32_t x = 120 + (int32_t)(84.0f * fm_sin_turns(a)), y = 120 - (int32_t)(84.0f * fm_sin_turns(a + 0.25f));
        int live = s->hits && idm_audible(t);
        if (p > 0.04f) {
            ui_circle(x, y, 16 + (int32_t)((1.0f - p) * 34.0f), trk_col(t));
            if (p > 0.4f)
                cv_line(120, 120, x, y, trk_col(t));
        }
        fx_ramp = &bank_family(s->sound)->ramp;
        if (live)
            idm_sound_form(s->sound, s->knob, x, y, 13.0f * (1.0f + 0.9f * p), p, K_INK, K_BG);
        else {
            fx_ramp = 0;
            idm_sound_form(s->sound, s->knob, x, y, 8.0f, 0.0f, K_FAINT, K_FAINT);
        }
        fx_ramp = 0;
    }
    {                                    /* the centre: the last hit, large */
        const track_t *s = &set.trk[top];
        fx_ramp = &bank_family(s->sound)->ramp;
        idm_sound_form(s->sound, s->knob, 120, 120, 34.0f * (1.0f + 0.35f * best), best, K_INK, K_BG);
        fx_ramp = 0;
        if (best > 0.5f)
            ui_circle(120, 120, 46 + (int32_t)((1.0f - best) * 40.0f), trk_col(top));
    }
}

static void idm_secs(char *t, float sec)   /* 0.120 s as 120MS, 1.5 s as 1.5S */
{
    int32_t ms = (int32_t)(sec * 1000.0f + 0.5f), n;
    if (ms < 1000) {
        ui_num(t, ms, 1);
        for (n = 0; t[n]; n++)
            ;
        t[n] = 'M';
        t[n + 1] = 'S';
        t[n + 2] = 0;
    } else {
        ui_num(t, ms / 1000, 1);
        for (n = 0; t[n]; n++)
            ;
        t[n] = '.';
        t[n + 1] = (char)('0' + (ms / 100) % 10);
        t[n + 2] = 'S';
        t[n + 3] = 0;
    }
}

static void idm_hz(char *t, float hz)      /* 440 as 440, 1200 as 1.2K */
{
    int32_t h = (int32_t)(hz + 0.5f), n;
    if (h < 1000) {
        ui_num(t, h, 1);
        return;
    }
    ui_num(t, h / 1000, 1);
    for (n = 0; t[n]; n++)
        ;
    if (h < 10000) {
        t[n++] = '.';
        t[n++] = (char)('0' + (h / 100) % 10);
    }
    t[n++] = 'K';
    t[n] = 0;
}

static float idm_svf_mag(uint32_t type, float f, float fc, float k)   /* a 2-pole SVF's gain at f */
{
    float w = f / fc, d = fm_sqrtf((1.0f - w * w) * (1.0f - w * w) + k * k * w * w);
    return type == 1u ? 1.0f / d : type == 2u ? w * w / d : k * w / d;
}

/* ENV: the track's AMP (its envelope drawn), FILTER and EQ (their curves, 20 Hz .. 20 kHz, +-24 dB) */
static void idm_env(void)
{
    const track_t *s = cur();
    const chainv_t lv = idm_chainv(set.sel), *m = &lv;   /* the values as they play: an LFO's sweep shows */
    uint32_t p = ui.page[CTX_ENV], i;
    uint16_t col = trk_col(set.sel);
    char a[4][10];
    const char *vals[4] = {a[0], a[1], a[2], a[3]};
    static const char *const NAMES[NENV][4] = {{"ATTACK", "HOLD", "DECAY", "ENV>FILT"}, {"TYPE", "CUTOFF", "RESO", "DRIVE"},
                                               {"LOW", "MID", "HIGH", "MID FREQ"}, {"PAN", "WIDTH", "", ""}};
    static const char *const TYPE[4] = {"OFF", "LP", "HP", "BP"};
    float v[4];
    int32_t gx0 = 8, gx1 = 232, gy0 = 40, gy1 = 168, gm = (gy0 + gy1) / 2, x, px = 0, py = 0;
    ui_text(8, 26, 1, idm_tname(s), col);
    cv_rect(gx0, gy1, gx1 - gx0, 1, K_FAINT);
    if (p == NP_AMP) {
        float ta = idm_env_secs_a(m->env_a), th = idm_env_secs_h(m->env_h), td = m->env_d ? idm_env_secs_d(m->env_d) : 0.0f;
        float span = fm_maxf(0.5f, (ta + th + td * 0.6f) * 1.15f), pxs = (float)(gx1 - gx0) / span;
        if (!m->env_a && !m->env_d) {
            cv_rect(gx0, gy0 + 8, gx1 - gx0, 2, col);
            ui_text_c(120, gm, 1, "OFF: EACH SOUND AS IT IS", K_DIM);
        } else
            for (x = 0; x <= gx1 - gx0; x += 2) {   /* the shape: rise, hold, fall (or stay open) */
                float t = (float)x / pxs, e;
                int32_t y;
                if (t < ta)
                    e = t / ta;
                else if (t < ta + th || !m->env_d)
                    e = 1.0f;
                else
                    e = fm_expf(-6.9f * (t - ta - th) / td);
                y = gy1 - 4 - (int32_t)(e * (float)(gy1 - gy0 - 12));
                if (x) {
                    cv_line(gx0 + px, py, gx0 + x, y, col);
                    cv_line(gx0 + px, py + 1, gx0 + x, y + 1, col);
                }
                px = x;
                py = y;
            }
        if (m->env_a || m->env_d)        /* where it is now */
            cv_rect(gx1 - 4, gy1 - 4 - (int32_t)(chain[set.sel].env * (float)(gy1 - gy0 - 12)), 4, 3, K_AMBER);
        idm_secs(a[0], ta);
        idm_secs(a[1], th);
        if (m->env_d)
            idm_secs(a[2], td);
        else {
            a[2][0] = 'O';
            a[2][1] = 'F';
            a[2][2] = 'F';
            a[2][3] = 0;
        }
        idm_signed(a[3], m->env_f);
        v[0] = (float)m->env_a / 127.0f;
        v[1] = (float)m->env_h / 127.0f;
        v[2] = (float)m->env_d / 127.0f;
        v[3] = ((float)m->env_f + 64.0f) / 127.0f;
    } else if (p == NP_PAN) {            /* the stereo field: where the track sits, how wide, its hits as height */
        int32_t cx = 120 + m->pan * 100 / 64, hw = 3 + (int32_t)(18.0f * (1.0f + (float)m->width / 64.0f));
        int32_t x0 = cx - hw < 20 ? 20 : cx - hw, x1 = cx + hw > 220 ? 220 : cx + hw;
        int32_t h = 6 + (int32_t)(trk_pulse[set.sel] * 40.0f);
        ui_text(8, gm - 3, 1, "L", K_MID);
        ui_text_r(232, gm - 3, 1, "R", K_MID);
        cv_rect(20, gm, 200, 1, K_FAINT);
        cv_rect(120, gm - 30, 1, 61, K_DIM);
        cv_rect(x0, gm - h, x1 - x0 + 1, 2 * h + 1, col);
        cv_rect(cx, gm - 52, 1, 105, K_AMBER);
        if (m->pan == 0) {
            a[0][0] = 'C';
            a[0][1] = 0;
        } else {
            a[0][0] = m->pan < 0 ? 'L' : 'R';
            ui_num(a[0] + 1, (m->pan < 0 ? -m->pan : m->pan) * 100 / 64, 1);
        }
        ui_num(a[1], 100 + m->width * 100 / 64, 1);
        for (i = 0; a[1][i]; i++)
            ;
        a[1][i] = '%';
        a[1][i + 1] = 0;
        a[2][0] = a[3][0] = 0;
        v[0] = ((float)m->pan + 64.0f) / 127.0f;
        v[1] = ((float)m->width + 64.0f) / 127.0f;
        v[2] = v[3] = 0.0f;
    } else {                             /* FILTER, EQ: the curve */
        float fc = idm_cut_hz_v(m->f_cut, m->env_f, 0.0f), k = 2.0f - 1.9f * (float)m->f_res / 127.0f;
        float glo = idm_eq_gain(m->eq_lo) - 1.0f, gmid = idm_eq_gain(m->eq_mid) - 1.0f, ghi = idm_eq_gain(m->eq_hi) - 1.0f;
        float fm = 1000.0f * fm_exp2f((float)m->eq_freq / 64.0f * 2.32f);
        cv_rect(gx0, gm, gx1 - gx0, 1, K_FAINT);   /* 0 dB */
        for (x = 0; x <= gx1 - gx0; x += 2) {
            float f = 20.0f * fm_exp2f((float)x / (float)(gx1 - gx0) * 9.97f), g, db;
            int32_t y;
            if (p == NP_FILTER)
                g = m->f_type ? idm_svf_mag(m->f_type, f, fc, k) : 1.0f;
            else
                g = (1.0f + glo * idm_svf_mag(1, f, 120.0f, 1.41f)) * (1.0f + gmid * idm_svf_mag(3, f, fm, 1.4f))
                    * (1.0f + ghi * idm_svf_mag(2, f, 6000.0f, 1.41f));
            db = 6.0206f * fm_log2f(fm_maxf(g, 0.001f));
            y = gm - (int32_t)(fm_clampf(db, -24.0f, 24.0f) * (float)(gy1 - gy0) / 50.0f);
            if (x) {
                cv_line(gx0 + px, py, gx0 + x, y, col);
                cv_line(gx0 + px, py + 1, gx0 + x, y + 1, col);
            }
            px = x;
            py = y;
        }
        if (p == NP_FILTER) {
            if (m->f_type)               /* the cutoff */
                cv_rect(gx0 + (int32_t)(fm_log2f(fc / 20.0f) / 9.97f * (float)(gx1 - gx0)), gy0, 1, gy1 - gy0, K_AMBER);
            else
                ui_text_c(120, gm - 14, 1, "OFF", K_DIM);
            for (i = 0; i < 4u; i++)
                a[0][i] = TYPE[m->f_type][i];
            idm_hz(a[1], fc);
            ui_num(a[2], m->f_res, 3);
            ui_num(a[3], m->f_drive, 3);
            v[0] = (float)m->f_type / 3.0f;
            v[1] = (float)m->f_cut / 127.0f;
            v[2] = (float)m->f_res / 127.0f;
            v[3] = (float)m->f_drive / 127.0f;
        } else {
            idm_db(a[0], m->eq_lo);
            idm_db(a[1], m->eq_mid);
            idm_db(a[2], m->eq_hi);
            if (!m->eq_lo && !m->eq_mid && !m->eq_hi)   /* (0.34.1: all three flat, the EQ off, costing nothing) */
                ui_text_c(120, gm - 14, 1, "OFF", K_DIM);
            idm_hz(a[3], fm);
            v[0] = ((float)m->eq_lo + 63.0f) / 126.0f;
            v[1] = ((float)m->eq_mid + 63.0f) / 126.0f;
            v[2] = ((float)m->eq_hi + 63.0f) / 126.0f;
            v[3] = ((float)m->eq_freq + 64.0f) / 127.0f;
        }
        ui_text(gx0, gy1 + 3, 1, "20", K_DIM);
        ui_text_r(gx1, gy1 + 3, 1, "20K", K_DIM);
    }
    idm_gauge4(NAMES[p], vals, v, col);
}

/* FX: SEND (the track's sends, CRUSH on a sine), DELAY (its echoes over a bar, left up and right down), REVERB (its
 * tail, the highs falling faster as DAMP closes); each with the bus's return as a meter, right */
static void idm_fx_page(void)
{
    const track_t *s = cur();
    const chainv_t lv = idm_chainv(set.sel), *m = &lv;   /* (as they play: an LFO on a send shows) */
    uint32_t p = ui.page[CTX_FX], i;
    uint16_t col = trk_col(set.sel);
    char a[4][10];
    const char *vals[4] = {a[0], a[1], a[2], a[3]};
    static const char *const NAMES[NFX][4] = {{"DELAY", "REVERB", "BITS", "RATE"}, {"TIME", "FEEDBACK", "TONE", "SPREAD"},
                                              {"SIZE", "DECAY", "DAMP", "DLY>REV"}, {"SWEEP", "RESO", "CRUSH", "THROW FB"}};
    float v[4];
    int32_t gx0 = 8, gx1 = 220, gy0 = 40, gy1 = 168, gm = (gy0 + gy1) / 2, x;
    int32_t mh = (int32_t)(fm_minf(fxb.peak * 1.4f, 1.0f) * (float)(gy1 - gy0));   /* the return, right */
    cv_rect(228, gy0, 4, gy1 - gy0, K_FAINT);
    cv_rect(228, gy1 - mh, 4, mh, K_CYAN);
    cv_rect(gx0, gy1, gx1 - gx0, 1, K_FAINT);
    if (p == FP_SEND) {
        int32_t hd = m->snd_d * 100 / 127, hr = m->snd_r * 100 / 127, py = 0;
        float bits = 15.0f - (float)m->bits / 127.0f * 13.0f, hold = fm_exp2f((float)m->rate / 127.0f * 5.0f);
        float q = fm_exp2f((bits - 2.0f) * 0.5f), held = 0.0f, acc = 1.0f;   /* (drawn coarser than it is: seen) */
        ui_text(8, 26, 1, idm_tname(s), col);
        ui_text_c(34, gy1 - 116, 1, "DLY", K_MID);
        ui_text_c(80, gy1 - 116, 1, "REV", K_MID);
        cv_rect(22, gy1 - 100, 24, 100, K_FAINT);
        cv_rect(68, gy1 - 100, 24, 100, K_FAINT);
        cv_rect(22, gy1 - hd, 24, hd, col);
        cv_rect(68, gy1 - hr, 24, hr, col);
        ui_text_c(170, 26, 1, m->bits || m->rate ? "CRUSH" : "CRUSH OFF", m->bits || m->rate ? K_INK : K_DIM);
        for (x = 0; x <= 100; x++) {     /* a sine through CRUSH: the rate holds it, the bits step it */
            float w = fm_sinf((float)x / 100.0f * 6.2832f);
            int32_t y;
            acc += 1.0f / (hold * 1.5f);
            if (acc >= 1.0f || x == 0) {
                acc = acc >= 1.0f ? acc - 1.0f : acc;
                held = w;
            }
            y = gm - (int32_t)(fm_floorf(held * q + 0.5f) / q * 46.0f);
            if (x)
                cv_line(118 + x - 1, py, 118 + x, y, col);
            py = y;
        }
        for (i = 0; i < 2u; i++)
            if ((i ? m->snd_r : m->snd_d) == 0)
                idm_scpy(a[i], "OFF");
            else
                idm_pct(a[i], (uint32_t)(i ? m->snd_r : m->snd_d));
        if (m->bits)
            ui_num(a[2], (int32_t)(bits + 0.5f), 1);
        else
            idm_scpy(a[2], "OFF");
        if (m->rate) {
            uint32_t z;
            ui_num(a[3], (int32_t)(44.1f / hold + 0.5f), 1);
            for (z = 0; a[3][z]; z++)
                ;
            a[3][z] = 'K';
            a[3][z + 1] = 0;
        } else
            idm_scpy(a[3], "OFF");
        v[0] = (float)m->snd_d / 127.0f;
        v[1] = (float)m->snd_r / 127.0f;
        v[2] = (float)m->bits / 127.0f;
        v[3] = (float)m->rate / 127.0f;
    } else if (p == FP_DELAY) {          /* the echoes: left up, right down, over a bar */
        float bars = FX_TIME_BARS[set.dly_time], fb = (float)set.dly_fb / 127.0f * 0.98f, sp = (float)set.dly_spread / 127.0f;
        float el = 1.0f, er = 1.0f - sp, pxb = (float)(gx1 - gx0);
        uint32_t k;
        ui_text(8, 26, 1, "ALL TRACKS", K_MID);
        for (k = 0; k <= 4u; k++)        /* the beats */
            cv_rect(gx0 + (int32_t)((float)k * pxb / 4.0f), gm - 2, 1, 5, K_DIM);
        cv_rect(gx0, gm, gx1 - gx0, 1, K_FAINT);
        cv_rect(gx0, gm - 52, 3, 52, K_INK);
        cv_rect(gx0, gm + 1, 3, 52, K_INK);
        for (k = 1; k < 64u; k++) {
            int32_t ex = gx0 + (int32_t)((float)k * bars * pxb), hl = (int32_t)(el * 52.0f), hr = (int32_t)(er * 52.0f);
            float nl, nr;
            if (ex > gx1 - 2 || (hl < 1 && hr < 1))
                break;
            cv_rect(ex, gm - hl, 3, hl, K_CYAN);
            cv_rect(ex, gm + 1, 3, hr, K_CYAN);
            nl = fb * (sp * er + (1.0f - sp) * el);
            nr = fb * (sp * el + (1.0f - sp) * er);
            el = nl;
            er = nr;
        }
        ui_text(gx0 + 8, gm - 54, 1, "L", K_DIM);
        ui_text(gx0 + 8, gm + 48, 1, "R", K_DIM);
        idm_scpy(a[0], FX_TIME_NAME[set.dly_time]);
        idm_pct(a[1], set.dly_fb);
        idm_pct(a[2], set.dly_tone);
        idm_pct(a[3], set.dly_spread);
        v[0] = (float)set.dly_time / (float)(NFXTIME - 1);
        v[1] = (float)set.dly_fb / 127.0f;
        v[2] = (float)set.dly_tone / 127.0f;
        v[3] = (float)set.dly_spread / 127.0f;
    } else if (p == FP_PUNCH) {          /* the keys: each its FX, lit while held */
        uint32_t h = punch_held;
        static const char *const SW[4] = {"1/4", "1/2", "1BAR", "2BAR"};
        {                                /* (0.25) the lane, or the song's track (this bar of it): a cell a 16th, a PUNCH */
            int32_t s16 = idm_song16(bar_frac), base = s16 >= 0 ? s16 & ~15 : -1;   /* starting there its number, */
            uint32_t ph = playing ? (uint32_t)(bar_frac * 16.0f) & 15u : 99u, prev = 0;  /* held on a bar; more at once */
            for (i = 0; i < 16u; i++) {  /* a dot; the play head under */
                uint32_t m = base >= 0 ? spk[base + (int32_t)i] : set.song_on && set.song_len ? 0u : idm_lane_mask(&set.trk[0], i);
                uint32_t nu = m & ~prev, k, n = 0;
                int32_t cx = 8 + (int32_t)i * 14;
                uint16_t c = pk_rec ? K_RED : col;
                for (k = 0; k < NPK; k++)
                    n += m >> k & 1u;
                if (nu) {
                    char kn[3] = {0, 0, 0};
                    for (k = 0; !(nu >> k & 1u); k++)
                        ;
                    cv_rect(cx, 22, 13, 11, c);
                    ui_num(kn, (int32_t)k + 1, 1);
                    ui_text_c(cx + 7, 24, 1, kn, K_BG);
                } else
                    cv_rect(cx, 30, 13, 3, m ? c : K_FAINT);
                if (n > 1u)
                    cv_rect(cx + 11, 19, 2, 2, c);
                if (i == ph)
                    cv_rect(cx, 35, 13, 2, K_INK);
                prev = m;
            }
        }
        for (i = 0; i < NPK; i++) {      /* (the sixteen white keys, four by four, left to right) */
            int32_t cx = gx0 + 2 + (int32_t)(i % 4u) * 53, cy = gy0 + 2 + (int32_t)(i / 4u) * 31;
            int on = (int)(h >> i & 1u);
            char kn[3] = {0, 0, 0};
            cv_rect(cx, cy, 49, 28, on ? col : K_FAINT);
            ui_text_c(cx + 24, cy + 6, 1, PK_NAME[i], on ? K_BG : K_INK);
            ui_num(kn, (int32_t)i + 1, 1);
            ui_text_c(cx + 24, cy + 17, 1, kn, on ? K_BG : K_DIM);
        }
        idm_scpy(a[0], SW[set.pk_sweep >> 5]);
        idm_pct(a[1], set.pk_reso);
        idm_pct(a[2], set.pk_crush);
        idm_pct(a[3], set.pk_throw);
        v[0] = (float)set.pk_sweep / 127.0f;
        v[1] = (float)set.pk_reso / 127.0f;
        v[2] = (float)set.pk_crush / 127.0f;
        v[3] = (float)set.pk_throw / 127.0f;
    } else {                             /* the tail: its reflections as lines, the highs (bright) falling faster */
        float dec = 0.3f * fm_exp2f((float)set.rev_decay / 127.0f * 5.0f), span = fm_maxf(1.0f, dec * 1.1f);
        float hi = dec * (1.0f - (float)set.rev_damp / 127.0f * 0.85f);
        int32_t step = 2 + (int32_t)set.rev_size / 24, h = gy1 - gy0 - 8;
        ui_text(8, 26, 1, "ALL TRACKS", K_MID);
        for (x = 0; x <= gx1 - gx0; x += step) {
            float t = (float)x / (float)(gx1 - gx0) * span;
            int32_t yl = (int32_t)(fm_expf(-6.9f * t / dec) * (float)h), yh = (int32_t)(fm_expf(-6.9f * t / hi) * (float)h);
            cv_rect(gx0 + x, gy1 - yl, 1, yl, K_CYAN_DIM);
            cv_rect(gx0 + x, gy1 - yh, 1, yh, K_CYAN);
        }
        idm_pct(a[0], set.rev_size);
        idm_secs(a[1], dec);
        idm_pct(a[2], set.rev_damp);
        idm_pct(a[3], set.dly_rev);
        v[0] = (float)set.rev_size / 127.0f;
        v[1] = (float)set.rev_decay / 127.0f;
        v[2] = (float)set.rev_damp / 127.0f;
        v[3] = (float)set.dly_rev / 127.0f;
    }
    idm_gauge4(NAMES[p], vals, v, col);
}

static const char *const LFO_SHAPE[NSHAPE] = {"SINE", "TRI", "SAW UP", "SAW DN", "SQUARE", "S+H", "DRIFT"};
static const char *const LFO_DEST[NDEST] = {"OFF", "K1", "K2", "K3", "K4", "PITCH", "VOLUME", "CHANCE", "CUTOFF", "RESO",
                                            "DRIVE", "ATTACK", "DECAY", "ENV>F", "EQ LO", "EQ MID", "EQ HI", "EQ FRQ", "WARP",
                                            "STEPS", "FILL", "SPEED", "PAN", "WIDTH", "DLY SND",
                                            "REV SND", "BITS", "RATE", "P1", "P2", "P3", "P4", "P5", "P6", "P7",
                                            "P8", "P9", "P10", "P11", "P12", "P13", "P14", "P15", "P16", "GEN LOCK", "GEN RANGE"};
static const char *const LFO_RATE[LFO_RATE_MAX - LFO_RATE_MIN + 1] = {
    "16 BAR", "8 BAR", "4 BAR", "2 BAR", "1 BAR", "1/2", "1/4", "1/8", "1/16", "1/32",
    "0.1HZ", "0.2HZ", "0.5HZ", "1HZ", "2HZ", "3HZ", "5HZ", "8HZ", "12HZ", "20HZ"};
static const char *idm_dest_name(const track_t *s, uint32_t d)   /* a destination, the sound's knobs by name */
{
    if (d >= LD_P1 && d < LD_P1 + 16u && bank_eng(s->sound))
        return EP_NAME[bank_eng(s->sound)][d - LD_P1];
    return d >= LD_K1 && d <= LD_K4 ? bank_engine(s->sound)->knob[d - LD_K1] : LFO_DEST[d < NDEST ? d : 0];
}

/* LFO: one of the track's two: its wave (a turn, as deep as its DEPTH), where it is now, where it goes */
/* (0.27) GEN: the register (its LENGTH bits, the one coming round marked), the value at each of the ring's steps as
 * it last passed (HITS: the ones it played lit), what it drives, the four knobs */
static const char *idm_gen_dest_name(const track_t *s, uint32_t d)
{
    static const char *const N[GD_P1] = {"OFF", "HITS", "PITCH", "SOUND", "VOL"};
    if (d == GD_ORDER)
        return "ORDER";
    if (d < GD_P1)
        return N[d];
    return idm_eng(s) ? EP_NAME[idm_eng(s)][(d - GD_P1) & 15u] : bank_engine(s->sound)->knob[(d - GD_P1) & 3u];
}
static void idm_gen_page(void)
{
    const track_t *s = cur();
    uint32_t len = s->gen_len ? s->gen_len : 8u, rl = idm_gen_len(s), r = gen_reg[set.sel], i, n = trk_steps[set.sel] ? trk_steps[set.sel] : s->steps;
    uint16_t col = trk_col(set.sel), on = s->gen_dest ? col : K_DIM;
    int32_t lk = idm_gen_lock(set.sel), rg = idm_gen_rng(set.sel);   /* (0.31: as played, EVOLVE's LFO on them) */
    const char *how = lk >= 120 ? "LOOPS" : lk <= 8 ? "NEW EACH TIME" : "SLIPS";
    char a[4][10];
    const char *vals[4] = {a[0], a[1], a[2], a[3]};
    static const char *const NAMES[4] = {"LOCK", "LENGTH", "DEST", "RANGE"};
    float v[4];
    int32_t cw = 224 / (int32_t)rl;
    if (chop_mode)                       /* (0.30) CHOPPED: the keys held */
        how = chop_mode == 1u ? "CHOP: JUMPED" : "CHOP: LOOPED";
    ui_text(8, 26, 1, idm_tname(s), col);
    ui_text_r(232, 26, 1, how, chop_mode ? K_AMBER : on);
    for (i = 0; i < rl; i++) {           /* the register: oldest left, the bit coming round outlined */
        int32_t x = 8 + (int32_t)i * cw;
        uint32_t bit = r >> (rl - 1u - i) & 1u;
        cv_rect(x + 1, 40, cw - 2, 14, bit ? on : K_FAINT);
        if (i == 0u)
            cv_rect(x + 1, 56, cw - 2, 2, K_AMBER);
    }
    for (i = 0; i < n && i < MAXSTEPS; i++) {   /* the value at each step, last time round */
        int32_t x = 8 + (int32_t)i * 14, h = 4 + (int32_t)gen_v[set.sel][i] * 60 / 255;
        int lit = s->gen_dest == GD_HITS ? (int)(gen_play[set.sel] >> i & 1u) : s->gen_dest != GD_OFF;
        cv_rect(x, 132 - h, 12, h, lit ? col : K_FAINT);
        if (trk_last[set.sel] == (int8_t)i && trk_pulse[set.sel] > 0.4f)
            cv_rect(x, 134, 12, 2, K_INK);
    }
    if (chop_mode && n) {                /* (0.30) CHOP: the steps the keys hold, underlined */
        uint32_t lo = (chop_a * n + 8u) / 16u % n, hi = chop_mode == 1u ? lo : (chop_b * n + 8u) / 16u % n;
        if (hi < lo)
            hi = lo;
        cv_rect(8 + (int32_t)lo * 14, 138, (int32_t)(hi - lo + 1u) * 14 - 2, 3, K_AMBER);
    }
    {
        char to[16] = {'>', ' ', 0};
        const char *dn = idm_gen_dest_name(s, s->gen_dest);
        for (i = 0; dn[i] && i < 12u; i++)
            to[2 + i] = dn[i];
        to[2 + i] = 0;
        if (s->gen_dest)
            ui_text_c(120, 150, 2, to, K_INK);
        else
            ui_text_c(120, 154, 1, "DEST: TURN K3", K_DIM);
    }
    ui_num(a[0], s->gen_lock, 3);
    ui_num(a[1], (int32_t)len, 2);
    {
        const char *dn = idm_gen_dest_name(s, s->gen_dest);
        for (i = 0; dn[i] && i < 8u; i++)
            a[2][i] = dn[i];
        a[2][i] = 0;
    }
    ui_num(a[3], s->gen_range, 3);
    v[0] = (float)lk / 127.0f;
    v[1] = (float)(len - 2u) / 14.0f;
    v[2] = s->gen_dest ? 1.0f : 0.0f;
    v[3] = (float)rg / 127.0f;
    idm_gauge4(NAMES, vals, v, col);
}

static void idm_lfo_page(void)
{
    const track_t *s = cur();
    uint32_t j = ui.page[CTX_LFO] & 1u, sh = s->lfo[j].shape;
    uint16_t col = trk_col(set.sel);
    static const char *const MN[NLMODE] = {"FREE", "RETRIG", "ONCE"};
    static const float SHV[8] = {0.6f, -0.3f, 0.9f, -0.8f, 0.1f, 0.5f, -0.6f, 0.2f};   /* a picture of random */
    char a[4][10];
    const char *vals[4] = {a[0], a[1], a[2], a[3]};
    static const char *const NAMES[4] = {"SHAPE", "RATE", "DEPTH", "DEST"};
    float v[4], d = (float)s->lfo[j].depth / 63.0f, ph = lfo_ph[set.sel][j];
    int32_t gx0 = 8, gx1 = 232, gy0 = 44, gy1 = 140, gm = (gy0 + gy1) / 2, amp = (gy1 - gy0) / 2 - 4, x, px = 0, py = 0;
    uint32_t i;
    ui_text(8, 26, 1, idm_tname(s), col);
    ui_text_r(232, 26, 1, MN[s->lfo[j].mode < NLMODE ? s->lfo[j].mode : 0], s->lfo[j].mode ? K_AMBER : K_MID);
    cv_rect(gx0, gm, gx1 - gx0, 1, K_FAINT);
    for (x = 0; x <= gx1 - gx0; x += 2) {   /* the wave, a turn across */
        float u = (float)x / (float)(gx1 - gx0), w;
        int32_t y;
        if (sh == LS_SH)
            w = SHV[(uint32_t)(u * 7.999f)];
        else if (sh == LS_DRIFT) {
            float q = u * 7.0f, f = q - fm_floorf(q);
            uint32_t k = (uint32_t)q;
            w = SHV[k] + (SHV[k + 1u] - SHV[k]) * (0.5f - 0.5f * dsp_sin(f * 0.5f + 0.25f));
        } else
            w = idm_lfo_wave(0, 0, sh, u);
        y = gm - (int32_t)(w * d * (float)amp);
        if (x) {
            cv_line(gx0 + px, py, gx0 + x, y, s->lfo[j].dest ? col : K_DIM);
            cv_line(gx0 + px, py + 1, gx0 + x, y + 1, s->lfo[j].dest ? col : K_DIM);
        }
        px = x;
        py = y;
    }
    if (s->lfo[j].depth && s->lfo[j].dest) {   /* where it is now */
        int32_t cx = gx0 + (int32_t)(ph * (float)(gx1 - gx0)), cy = gm - (int32_t)(lfo_out[set.sel][j] * (float)amp);
        ui_disc(cx, cy, 4, K_AMBER);
    }
    if (s->lfo[j].dest) {
        char to[16] = {'>', ' ', 0};
        const char *dn = idm_dest_name(s, s->lfo[j].dest);
        for (i = 0; dn[i] && i < 12u; i++)
            to[2 + i] = dn[i];
        to[2 + i] = 0;
        ui_text_c(120, 150, 2, to, K_INK);
    } else
        ui_text_c(120, 154, 1, "DEST: TURN K4", K_DIM);
    for (i = 0; LFO_SHAPE[sh][i] && i < 8u; i++)
        a[0][i] = LFO_SHAPE[sh][i];
    a[0][i] = 0;
    for (i = 0; LFO_RATE[s->lfo[j].rate - LFO_RATE_MIN][i] && i < 8u; i++)
        a[1][i] = LFO_RATE[s->lfo[j].rate - LFO_RATE_MIN][i];
    a[1][i] = 0;
    idm_signed(a[2], (int32_t)s->lfo[j].depth * 100 / 63);
    {
        const char *dn = idm_dest_name(s, s->lfo[j].dest);
        for (i = 0; dn[i] && i < 8u; i++)
            a[3][i] = dn[i];
        a[3][i] = 0;
    }
    v[0] = (float)sh / (float)(NSHAPE - 1);
    v[1] = (float)(s->lfo[j].rate - LFO_RATE_MIN) / (float)(LFO_RATE_MAX - LFO_RATE_MIN);
    v[2] = ((float)s->lfo[j].depth + 63.0f) / 126.0f;
    v[3] = (float)idm_dest_pos(s->lfo[j].dest) / (float)(NDEST - 1);
    idm_gauge4(NAMES, vals, v, col);
}

static void idm_lines(int32_t y, const char *const *l, uint32_t n)   /* GLO: a page's few lines of text */
{
    uint32_t i;
    for (i = 0; i < n; i++)
        ui_text(8, y + 14 * (int32_t)i, 1, l[i], i == 0u ? K_INK : K_MID);
}

static void idm_glo_midi(void)
{
    char a[4][10];
    const char *vals[4] = {a[0], a[1], a[2], a[3]};
    static const char *const NAMES[4] = {"CLOCK", "NOTE IN", "NOTE OUT", "PUNCH IN"};
    const char *L[6] = {0, "CLOCK: OUT, OR IN (ANOTHER LEADS)", "NOTES IN: C2-G2 PLAY T1-T8,", "  THE REST PLAY THE TRACK",
                        "NOTES OUT: T1-T8 SEND C2-G2", 0};
    char usb[40], pads[40];
    float v[4];
    int in = plat_midi_ago(PORT_USB, 0) < 150u || plat_midi_ago(PORT_TRS, 0) < 150u, out = plat_midi_ago(PORT_USB, 1) < 150u;
    if (!set.usb_host)                   /* the first line: the USB port, a computer's or a controller's (key 1) */
        idm_scpy(usb, "USB: A COMPUTER  KEY 1: A CONTROLLER");
    else if (plat_usb_host_state() == USBH_CONNECTED) {
        const char *nm = plat_usb_host_name();
        uint32_t i, j;
        idm_scpy(usb, "USB: ");
        for (i = 5, j = 0; nm[j] && i < 31u; j++)
            usb[i++] = nm[j] >= 'a' && nm[j] <= 'z' ? (char)(nm[j] - 32) : nm[j];
        if (i == 5u)
            idm_scpy(usb + 5, "A CONTROLLER");
        else
            usb[i] = 0;
    } else
        idm_scpy(usb, "USB: CONTROLLER? PLUG ONE IN");
    L[0] = usb;
    if (set.pk_ch) {                     /* the last: PUNCH from the pads */
        char nb[6];
        idm_scpy(pads, "PADS: PUNCH, PAD 1 NOTE ");
        ui_num(nb, set.pk_base ? set.pk_base : 36, 1);
        idm_scpy(pads + 24, nb);
        idm_scpy(pads + 24 + (nb[1] ? (nb[2] ? 3 : 2) : 1), " SEL+PAD");
    } else
        idm_scpy(pads, "PUNCH IN: 16 PADS PLAY PUNCH");
    L[5] = pads;
    idm_lines(30, L, 6);
    ui_text(8, 124, 1, "IN", K_DIM);
    ui_disc(26, 127, 3, in ? K_AMBER : K_FAINT);
    ui_text(44, 124, 1, "OUT", K_DIM);
    ui_disc(68, 127, 3, out ? K_AMBER : K_FAINT);
    a[0][0] = 0;
    {
        const char *t = set.clk_out == CLK_IN ? (ext_bpm > 0.0f ? "IN OK" : "IN") : set.clk_out ? "OUT" : "OFF";
        uint32_t i;
        for (i = 0; t[i]; i++)
            a[0][i] = t[i];
        a[0][i] = 0;
    }
    if (set.ch_in) {
        a[1][0] = 'C';
        a[1][1] = 'H';
        ui_num(a[1] + 2, set.ch_in, 2);
    } else {
        a[1][0] = 'O';
        a[1][1] = 'F';
        a[1][2] = 'F';
        a[1][3] = 0;
    }
    if (set.ch_out) {
        a[2][0] = 'C';
        a[2][1] = 'H';
        ui_num(a[2] + 2, set.ch_out, 2);
    } else {
        a[2][0] = 'O';
        a[2][1] = 'F';
        a[2][2] = 'F';
        a[2][3] = 0;
    }
    if (set.pk_ch) {
        a[3][0] = 'C';
        a[3][1] = 'H';
        ui_num(a[3] + 2, set.pk_ch, 2);
    } else
        idm_scpy(a[3], "OFF");
    v[0] = (float)set.clk_out / (float)CLK_IN;
    v[1] = (float)set.ch_in / 16.0f;
    v[2] = (float)set.ch_out / 16.0f;
    v[3] = (float)set.pk_ch / 16.0f;
    idm_gauge4(NAMES, vals, v, K_CYAN);
}

/* GLO's SONGS page: the demo and the 8 slots, K1 choosing; white keys 1 LOAD, 2 SAVE, 3 CLEAR, each pressed twice when
 * it replaces something (within 3 s) */
static int idm_entry_slot(uint32_t e)     /* an entry as idm_song_load takes it */
{
    return e == 0u ? SONG_LOAD_INIT : e < ENTRY_SLOT0 ? -(int)e : (int)(e - ENTRY_SLOT0);
}
static void idm_songs_read(void)
{
    uint32_t i;
    song_have[0] = 1;
    memset(&song_list[0], 0, sizeof song_list[0]);
    song_list[0].bpm = 128;
    idm_scpy(song_list[0].name, "PLAIN");
    for (i = 1; i < NENTRY; i++)
        song_have[i] = (int8_t)(idm_song_info(idm_entry_slot(i), &song_list[i]) == 0);
    song_seen = 1;
}
static void idm_songs_pend(void)        /* the chosen slot's name, or a new one (a slot without) */
{
    if (!song_seen)
        idm_songs_read();
    if (song_cur >= ENTRY_SLOT0 && song_have[song_cur] && song_list[song_cur].name[0])
        memcpy(song_pend, song_list[song_cur].name, SONG_NAME);
    else {
        song_seed = song_seed * 1103515245u + plat_ms() + 12345u;
        idm_song_name(song_seed, song_pend);
    }
}
static void idm_entry_label(uint32_t e, char *out)   /* how the message names an entry */
{
    if (e == 0u)
        idm_scpy(out, "INIT");
    else if (song_have[e] && song_list[e].name[0]) {
        memcpy(out, song_list[e].name, SONG_NAME);
        out[SONG_NAME] = 0;
    } else if (e < ENTRY_SLOT0)
        idm_scpy(out, "THE DEMO");
    else {
        idm_scpy(out, "SONG ");
        out[5] = (char)('1' + e - ENTRY_SLOT0);
        out[6] = 0;
    }
}
static void idm_songs_key(uint32_t w)
{
    char nm[SONG_NAME + 4];
    int fixed = song_cur < ENTRY_SLOT0, r;   /* (INIT and the demos: load only) */
    if (!song_seen)
        idm_songs_read();
    if (!song_pend[0])
        idm_songs_pend();
    idm_entry_label(song_cur, nm);
    if (fixed && w != 0u) {
        app_say(song_cur ? "THE DEMOS" : "INIT", "STAY AS THEY ARE");
        return;
    }
    if (w != 1u || song_have[song_cur]) {   /* (a SAVE into an empty slot: at once) */
        if (song_arm != w + 1u || plat_ms() - song_arm_at > 3000u) {
            song_arm = (uint8_t)(w + 1u);
            song_arm_at = plat_ms();
            app_say(w == 0u ? "AGAIN: REPLACES" : w == 1u ? "AGAIN: OVER" : "AGAIN: CLEARS",
                    w == 0u ? "THE PATTERNS" : nm);
            ui.redraw = 1;
            return;
        }
    }
    song_arm = 0;
    if (w == 0u) {
        r = idm_song_load(idm_entry_slot(song_cur));
        app_say(r == 0 ? "LOADED" : r == 3 ? "STOP FIRST" : "NOTHING TO LOAD", r == 0 ? nm : "");
    } else if (w == 1u) {
        r = idm_song_save(song_cur - ENTRY_SLOT0, song_pend);
        memcpy(nm, song_pend, SONG_NAME);
        nm[SONG_NAME] = 0;
        app_say(r == 0 ? "SAVED" : r == 1 ? "TOO BIG" : r == 3 ? "STOP FIRST" : "NOT SAVED", r == 0 ? nm : "");
    } else {
        idm_song_clear(song_cur - ENTRY_SLOT0);
        app_say("CLEARED", nm);
    }
    idm_songs_read();
    idm_songs_pend();
    ui.redraw = 1;
}
static void idm_glo_songs(void)
{
    uint32_t i;
    if (!song_seen)
        idm_songs_read();
    if (!song_pend[0])
        idm_songs_pend();
    if (song_arm && plat_ms() - song_arm_at > 3000u)
        song_arm = 0;
    for (i = 0; i < NENTRY; i++) {
        int32_t y = 28 + (int32_t)i * 13;
        char a[12], lab[4] = {(char)('1' + i - ENTRY_SLOT0), 0, 0, 0}, nm[SONG_NAME + 1];
        int at = i == song_cur, mine = set.song_slot == (i == 0u ? SONG_INIT : i < ENTRY_SLOT0 ? SONG_DEMO0 + i - 1u
                                                                                             : i - ENTRY_SLOT0 + 1u);
        if (at)
            cv_rect(4, y - 3, 232, 13, K_FAINT);
        if (mine)
            cv_rect(8, y, 3, 7, K_CYAN);
        ui_text(16, y, 1, i == 0u ? "INIT" : i < ENTRY_SLOT0 ? "DEMO" : lab, at ? K_INK : K_MID);
        if (song_have[i]) {
            memcpy(nm, song_list[i].name, SONG_NAME);
            nm[SONG_NAME] = 0;
            if (!nm[0])
                idm_scpy(nm, "UNNAMED");
            ui_text(52, y, 1, nm, at ? K_INK : i < ENTRY_SLOT0 ? K_CYAN_DIM : K_DIM);
            ui_num(a, song_list[i].bpm, 1);
            idm_scpy(a + (song_list[i].bpm >= 100 ? 3 : 2), " BPM");
            ui_text_r(232, y, 1, a, at ? K_INK : K_DIM);
        } else
            ui_text(52, y, 1, "EMPTY", at ? K_DIM : K_FAINT);
    }
    for (i = 0; i < 3u; i++) {           /* the keys */
        static const char *const ACT[3] = {"LOAD", "SAVE", "CLEAR"};
        static const char *const KEY[3] = {"KEY 1", "KEY 2", "KEY 3"};
        int32_t x = 8 + (int32_t)i * 76;
        int armed = song_arm == i + 1u, off = song_cur < ENTRY_SLOT0 && i != 0u;
        cv_rect(x, 190, 72, 26, armed ? K_AMBER : K_FAINT);
        ui_text_c(x + 36, 194, 1, armed ? "AGAIN" : ACT[i], armed ? K_BG : off ? K_DIM : K_INK);
        ui_text_c(x + 36, 205, 1, KEY[i], armed ? K_BG : K_DIM);
    }
    if (song_cur >= ENTRY_SLOT0) {       /* the name a SAVE gives; K2 another */
        char nm[SONG_NAME + 1];
        memcpy(nm, song_pend, SONG_NAME);
        nm[SONG_NAME] = 0;
        ui_text(8, 221, 1, "NAME", K_DIM);
        ui_text(56, 221, 1, nm, K_AMBER);
        cv_rect(56 + 6 * (int32_t)song_curs, 229, 5, 1, K_INK);   /* (0.33: the letter K4 turns) */
        ui_text(8, 232, 1, "K2 ROLLS ONE, K3 K4 SPELL IT", K_FAINT);
    } else
        ui_text(8, 226, 1, "K1: CHOOSE", K_DIM);
}

static void idm_user_key(uint32_t w)     /* (0.37.1) USER's keys: 1 LOAD, 2 KEEP, 3 CLEAR */
{
    usnd_t *x = &ubank[user_cur % NUSER];
    char nm[9];
    uint32_t now = plat_ms();
    int again = user_arm == w + 1u && now - user_arm_at < 3000u;
    memcpy(nm, x->name, 8);
    nm[8] = 0;
    if (w == 0u) {
        if (x->used) {
            idm_usr_apply(cur(), user_cur);
            set_dirty = 1;
            app_say("LOADED", nm);
        } else
            app_say("EMPTY", "");
        user_arm = 0;
    } else if ((x->used || w == 2u) && !again && (w == 2u ? x->used : 1)) {
        user_arm = (uint8_t)(w + 1u);    /* (replacing or emptying one: pressed again) */
        user_arm_at = now;
    } else if (w == 1u) {
        if (x->used && cur()->usr != user_cur + 1u)
            x->used = 0;                 /* (another sound into it: a new name) */
        idm_usr_keep_at(cur(), user_cur);
        cur()->usr = (uint8_t)(user_cur + 1u);
        user_dirty = 1;
        user_arm = 0;
        memcpy(nm, x->name, 8);
        app_say("KEPT AS", nm);
    } else if (w == 2u && x->used) {
        memset(x, 0, sizeof *x);
        user_dirty = 1;
        user_arm = 0;
        app_say("CLEARED", nm);
    }
    ui.redraw = 1;
}
static void idm_glo_user(void)           /* (0.37.1) the 32 user sounds: twelve at a time, the chosen one's name spelled */
{
    uint32_t i, top = user_cur < 6u ? 0u : user_cur > NUSER - 6u ? NUSER - 12u : user_cur - 6u;
    if (user_arm && plat_ms() - user_arm_at > 3000u)
        user_arm = 0;
    for (i = top; i < top + 12u; i++) {
        int32_t y = 28 + (int32_t)(i - top) * 13;
        int at = i == user_cur;
        char lab[4], nm[9];
        ui_num(lab, (int32_t)i + 1, 2);
        if (at)
            cv_rect(4, y - 3, 232, 13, K_FAINT);
        ui_text(12, y, 1, lab, at ? K_INK : K_DIM);
        if (ubank[i].used) {
            memcpy(nm, ubank[i].name, 8);
            nm[8] = 0;
            ui_text(36, y, 1, nm, at ? K_INK : K_MID);
            ui_text_r(232, y, 1, SOUND[ubank[i].sound % NSOUND].name, at ? K_DIM : K_FAINT);
            if (at)
                cv_rect(36 + 6 * (int32_t)user_curs, y + 8, 5, 1, K_AMBER);   /* (the letter K4 turns) */
        } else
            ui_text(36, y, 1, "EMPTY", at ? K_DIM : K_FAINT);
    }
    for (i = 0; i < 3u; i++) {           /* the keys */
        static const char *const ACT[3] = {"LOAD", "KEEP", "CLEAR"};
        static const char *const KEY[3] = {"KEY 1", "KEY 2", "KEY 3"};
        int32_t x = 8 + (int32_t)i * 76;
        int armed = user_arm == i + 1u;
        cv_rect(x, 190, 72, 26, armed ? K_AMBER : K_FAINT);
        ui_text_c(x + 36, 194, 1, armed ? "AGAIN" : ACT[i], armed ? K_BG : K_INK);
        ui_text_c(x + 36, 205, 1, KEY[i], armed ? K_BG : K_DIM);
    }
    ui_text(8, 224, 1, "K1 CHOOSES, K3 K4 SPELL ITS NAME", K_DIM);
}

static void idm_glo_audio(void)
{
    char a[8];
    const char *vals[4] = {a, "", "", ""};
    static const char *const NAMES[4] = {"VOLUME", "", "", ""};
    static const char *const L[] = {"OVER USB", "THE FM-1 IS RECORDABLE OVER THE", "CABLE, AND THE COMPUTER'S SOUND",
                                    "PLAYS THROUGH IT"};
    float v[4] = {(float)set.volume / 127.0f, 0.0f, 0.0f, 0.0f};
    uint32_t ch;
    idm_lines(30, L, 4);
    for (ch = 0; ch < 2u; ch++) {        /* the output, left and right */
        int32_t y = 104 + 16 * (int32_t)ch, w = (int32_t)(fm_minf(out_peak[ch], 1.0f) * 200.0f);
        ui_text(8, y, 1, ch ? "R" : "L", K_DIM);
        cv_rect(22, y, 200, 7, K_FAINT);
        cv_rect(22, y, w, 7, out_peak[ch] > 0.9f ? K_RED : K_CYAN);
    }
    idm_pct(a, set.volume);
    idm_gauge4(NAMES, vals, v, K_CYAN);
}

static void idm_cpu_pct(char *o, float v)   /* "12%" */
{
    uint32_t n;
    ui_num(o, (int32_t)(v + 0.5f), 1);
    for (n = 0; o[n]; n++)
        ;
    o[n] = '%';
    o[n + 1] = 0;
}
static void idm_glo_cpu(void)            /* (0.32) CPU: who spends the render's time; the worst moment lately */
{
    char a[8], b[8], why[40];
    uint32_t t, top = 0, j;
    float spk = cpu_spk_tot;
    ui_text(8, 26, 1, "NOW", K_DIM);
    idm_cpu_pct(a, cpu_tot);
    ui_text(8, 36, 2, a, cpu_tot > 80.0f ? K_RED : K_INK);
    ui_text(84, 26, 1, "WORST, 4 S", K_DIM);
    idm_cpu_pct(b, spk);
    ui_text(84, 36, 2, b, spk > 95.0f ? K_RED : spk > 80.0f ? K_AMBER : K_INK);
    ui_text_r(232, 26, 1, "DROPOUTS", K_DIM);
    ui_num(a, (int32_t)plat_xruns(), 1);
    ui_text_r(232, 36, 2, a, plat_xruns() ? K_RED : K_INK);
    for (t = 0; t < NCPU; t++) {         /* a row each: its share now (voices solid, its chain dim), the worst's a tick */
        int32_t y = 58 + 13 * (int32_t)t, wv, wc, ws;
        uint16_t col = t < NTRACK ? trk_col(t) : K_MID;
        float av = t < NTRACK ? cpu_avg_v[t] : cpu_avg[t], ac = t < NTRACK ? cpu_avg_c[t] : 0.0f;
        if (t < NTRACK) {
            char tn[3] = {'T', (char)('1' + t), 0};
            ui_text(8, y, 1, tn, col);
            ui_text(26, y, 1, idm_tname(&set.trk[t]), idm_audible(t) ? K_MID : K_FAINT);
        } else
            ui_text(8, y, 1, t == CPU_FX ? "FX BUS" : t == CPU_CLOCK ? "CLOCK, HITS" : t == CPU_LFO ? "LFOS" : "MIX, OTHER", K_MID);
        cv_rect(84, y + 2, 112, 3, K_FAINT);
        wv = (int32_t)(fm_minf(av, 40.0f) * 2.8f);
        wc = (int32_t)(fm_minf(av + ac, 40.0f) * 2.8f) - wv;
        ws = (int32_t)(fm_minf(cpu_spk[t], 40.0f) * 2.8f);
        cv_rect(84, y, wv, 7, col);
        if (wc > 0)
            cv_rect(84 + wv, y + 1, wc, 5, K_DIM);
        if (ws > 0)
            cv_rect(84 + ws, y - 1, 2, 9, K_INK);
        idm_cpu_pct(a, av + ac);
        ui_text_r(232, y, 1, a, av + ac > 15.0f ? K_AMBER : K_DIM);
        if (cpu_spk[t] > cpu_spk[top])
            top = t;
    }
    if (spk > 1.0f) {                    /* the worst moment's biggest share, and what in it */
        const char *who = top == CPU_FX ? "THE FX BUS" : top == CPU_CLOCK ? "THE CLOCK" : top == CPU_LFO ? "THE LFOS"
                        : top == CPU_REST ? "MIX, OTHER" : SOUND[set.trk[top].sound].name;
        char ctx[40], nb[6];
        uint32_t c = 0, q;                 /* (0.34) what was happening then: a pattern change, the hits, the voices */
        const char *bits[3];
        bits[0] = cpu_spk_bar == 2u ? "NEW PATTERN, " : cpu_spk_bar ? "BAR TURN, " : "";
        const char *what = "";
        if (top < NTRACK) {
            const track_t *s = &set.trk[top];
            what = cpu_spk_v[top] >= cpu_spk[top] * 0.5f ? ": ITS VOICES"
                 : s->f_type ? ": ITS FILTER" : s->eq_lo || s->eq_mid || s->eq_hi ? ": ITS EQ"
                 : s->crush_bits || s->crush_rate ? ": ITS CRUSH" : ": ITS CHAIN";
        }
        for (j = 0; who[j] && j < 20u; j++)
            why[j] = who[j];
        why[j] = 0;
        for (t = 0; what[t] && j < sizeof why - 1u; t++)
            why[j++] = what[t];
        why[j] = 0;
        ui_text(8, 216, 1, "WORST:", K_DIM);
        ui_text(50, 216, 1, why, K_AMBER);
        for (q = 0; bits[0][q]; q++)
            ctx[c++] = bits[0][q];
        ui_num(nb, cpu_spk_hits, 1);
        bits[1] = nb;
        for (q = 0; bits[1][q]; q++)
            ctx[c++] = bits[1][q];
        bits[2] = " HITS, ";
        for (q = 0; bits[2][q]; q++)
            ctx[c++] = bits[2][q];
        ui_num(nb, cpu_spk_voices, 1);
        for (q = 0; nb[q]; q++)
            ctx[c++] = nb[q];
        bits[2] = " VOICES";
        for (q = 0; bits[2][q] && c < sizeof ctx - 1u; q++)
            ctx[c++] = bits[2][q];
        ctx[c] = 0;
        ui_text(50, 228, 1, ctx, K_MID);   /* (0.34: what the worst moment had going on) */
    }
}

static void idm_glo_about(void)
{
    char cpu[12] = {'C', 'P', 'U', ' ', ' ', 0}, vo[16] = {'V', 'O', 'I', 'C', 'E', 'S', ' ', 0};
    uint32_t n;
    ui_title(8, 34, 2, IDM_ROLE, 0);
    ui_text(8, 58, 1, "VERSION " IDM_VERSION, K_CYAN);
    ui_text(8, 76, 1, "BY MIKE PODOLAK", K_MID);
    ui_text(8, 90, 1, "MIT LICENCE", K_MID);
    ui_text(8, 104, 1, "BUILT ON FM1-BASE (MPL-2.0)", K_DIM);
    ui_text(8, 118, 1, "AND FELUCCA-BSP", K_DIM);
    ui_num(cpu + 5, (int32_t)plat_cpu_pct(), 1);
    for (n = 0; cpu[n]; n++)
        ;
    cpu[n] = '%';
    cpu[n + 1] = 0;
    ui_text(8, 146, 1, cpu, plat_cpu_pct() > 80u ? K_RED : K_INK);
    ui_num(vo + 7, (int32_t)bank_voices(), 1);
    ui_text(96, 146, 1, vo, K_INK);
    ui_text(8, 174, 1, "MIKEPODOLAK.GITHUB.IO/IDMACHINE", K_CYAN);
}

static void idm_screen(void)
{
    if (ui.viz) {
        idm_viz();
        return;
    }
    idm_header();
    if (plat_ms() < ui.overlay_until) {
        idm_overlay();
        return;
    }
    if (ui.ctx == CTX_HOME) {
        switch (ui.page[CTX_HOME]) {
        case HP_ORBITS:
            idm_home_orbits();
            break;
        case HP_CLOCK:
            idm_home_clock();
            break;
        case HP_MIXER:
            idm_home_mixer();
            break;
        case HP_CHANCE:
            idm_home_chance();
            break;
        default:
            idm_home_song();
            break;
        }
    } else if (ui.ctx == CTX_SEQ) {
        if (ui.page[CTX_SEQ] == SP_PATTERN)
            idm_seq_pattern();
        else
            idm_seq_motion();
    } else if (ui.ctx == CTX_HELP) {
        if (ui.page[CTX_HELP] == GP_SONGS)
            idm_glo_songs();
        else if (ui.page[CTX_HELP] == GP_MIDI)
            idm_glo_midi();
        else if (ui.page[CTX_HELP] == GP_AUDIO)
            idm_glo_audio();
        else if (ui.page[CTX_HELP] == GP_CPU)
            idm_glo_cpu();
        else if (ui.page[CTX_HELP] == GP_USER)
            idm_glo_user();
        else if (ui.page[CTX_HELP] == GP_ABOUT)
            idm_glo_about();
        else
            idm_help();
    } else if (ui.ctx == CTX_LFO && ui.page[CTX_LFO] == 2u)
        idm_gen_page();
    else if (ui.ctx == CTX_LFO)
        idm_lfo_page();
    else if (ui.ctx == CTX_FX)
        idm_fx_page();
    else if (ui.ctx == CTX_ENV)
        idm_env();
    else if (ui.page[CTX_EDIT] == EP_FX)
        idm_edit_xf();
    else if (idm_sp(ui.page[CTX_EDIT]) < 0)
        idm_edit_tt(ui.page[CTX_EDIT]);
    else if (idm_eng(cur()))
        idm_edit_ep();
    else if (ui.step_edit >= 0)
        idm_edit_step();
    else
        idm_edit_sound();
}

static void idm_draw(void)
{
    uint32_t now = plat_ms(), t = now - ui.boot;
    int32_t y;
    for (y = 0; y < 240; y += UI_BAND) {
        int32_t h = 240 - y < UI_BAND ? 240 - y : UI_BAND;
        ui_band(y, h);
        if (t < SPLASH_MS)
            idm_splash(t);
        else
            idm_screen();
        ui_band_end();
    }
}

void app_ui_init(void)
{
    uint32_t i;
    touch_on(1);
    ui.boot = plat_ms();
    ui.knob_last = -1;
    ui.step_held = -1;
    ui.step_edit = -1;
    ui.ctx = CTX_HOME;                   /* (a restart starts at HOME's first page, as a power-on does) */
    for (i = 0; i < NCTX; i++)
        ui.page[i] = 0;
    ui.song_cur = 0;
    ui.redraw = 1;
    seed ^= plat_ms() * 2246822519u + 1u;
}

static void idm_usb_host(void)          /* PADS (0.20): what the port, a host, says */
{
    int m = plat_usb_host_msg();
    if (m == USBH_MSG_MIDI)
        app_say("USB CONTROLLER", "CONNECTED");
    else if (m == USBH_MSG_NOMIDI)
        app_say("USB DEVICE", "NOT MIDI");
    else if (m == USBH_MSG_LOW)
        app_say("USB CONTROLLER", "NEEDS POWER");
    else if (m == USBH_MSG_LOST || m == USBH_MSG_OFF)
        app_say("USB CONTROLLER", "GONE");
    if (m != USBH_MSG_NONE)
        ui.redraw = 1;
}

void app_frame(void)
{
    static uint32_t last_draw;
    uint32_t now = plat_ms(), i;
    int alive = 0;
    idm_input();
    idm_undo_watch();                    /* (0.35) */
    if (user_dirty && !(ui.ctx == CTX_HELP && ui.page[CTX_HELP] == GP_USER)) {   /* (0.37.1) the user sounds, once off USER */
        user_dirty = 0;
        plat_store_save(OBJ_USER, ubank, sizeof ubank);
    }
    idm_clock_in_watch();                /* (0.36) */
    idm_usb_host();
    idm_midi_in();
    {                                    /* the CPU guard: near the render budget, a voice a track until it eases */
        uint32_t pc = plat_cpu_pct();
        if (pc > 85u)
            bank_lean = 1;
        else if (pc < 70u)
            bank_lean = 0;
    }
    if (bars_seen != ui.bars_done) {     /* a bar went by: MUTATE and DRIFT */
        ui.bars_done = bars_seen;
        idm_each_bar();
    }
    alive |= fxb.peak > 0.002f || punch_held;   /* (the FX bus ringing: its meter falls; PUNCH held) */
    if (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_MIXER)   /* (0.31.1: the MIXER's meters falling) */
        for (i = 0; i < NTRACK; i++)
            alive |= trk_peak[i] > 0.001f;
    for (i = 0; i < NTRACK; i++)         /* (a hit fading, or an LFO moving something the screen shows) */
        alive |= trk_pulse[i] > 0.02f || (set.trk[i].lfo[0].depth && set.trk[i].lfo[0].dest)
                 || (set.trk[i].lfo[1].depth && set.trk[i].lfo[1].dest);
    if (now - ui.boot < SPLASH_MS + 100u || playing || alive || (ui.msg_until && now >= ui.msg_until)
        || (ui.overlay_until && now >= ui.overlay_until))
        ui.redraw = 1;
    if (ui.msg_until && now >= ui.msg_until)
        ui.msg_until = 0;
    if (ui.overlay_until && now >= ui.overlay_until)
        ui.overlay_until = 0;
    if (ui.redraw && now - last_draw >= 33u) {
        ui.redraw = 0;
        last_draw = now;
        idm_draw();
    }
}

#ifdef PLAT_HOST
float host_pre_pk, host_pre_over, host_post_over;
int app_expect(const char *what, int *got)
{
    const track_t *s = cur();
    if (!strcmp(what, "playing"))
        *got = playing;
    else if (!strcmp(what, "bpm"))
        *got = set.bpm;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else if (!strcmp(what, "ctx"))
        *got = ui.ctx;
    else if (!strcmp(what, "page"))
        *got = ui.page[ui.ctx];
    else if (!strcmp(what, "sel"))
        *got = set.sel;
    else if (!strncmp(what, "sfx", 3))  /* sfxKF: step K's own FX F (as stored: 0 the track's) */
        *got = s->sfx[atoi(what + 3) / 10 % MAXSTEPS][atoi(what + 3) % 10 & 3];
    else if (!strncmp(what, "sf", 2))        /* sfSF: step S's TRIG/TIME value F (255: the track's) */
        *got = s->st[atoi(what + 2) / 10 % MAXSTEPS][atoi(what + 2) % 10 % NSF];
    else if (!strcmp(what, "fired"))
        *got = (int)trk_hits[set.sel];
    else if (!strcmp(what, "note"))
        *got = s->note;
    else if (!strcmp(what, "level"))
        *got = s->level;
    else if (!strcmp(what, "envd"))
        *got = s->env_d;
    else if (!strcmp(what, "ftype"))
        *got = s->f_type;
    else if (!strcmp(what, "fcut"))
        *got = s->f_cut;
    else if (!strcmp(what, "eqlo"))
        *got = s->eq_lo;
    else if (!strcmp(what, "lfomod"))  /* what LFO 1 sends its destination now, x100 */
        *got = (int)(lfo_mod[set.sel][s->lfo[0].dest < NDEST ? s->lfo[0].dest : 0] * 100.0f);
    else if (!strncmp(what, "lfo", 3)) {   /* lfoJF: LFO J's field F (0 shape, 1 rate, 2 depth, 3 dest, 4 mode) */
        uint32_t j = (uint32_t)atoi(what + 3) / 10u & 1u, f = (uint32_t)atoi(what + 3) % 10u;
        *got = f == 0u ? s->lfo[j].shape : f == 1u ? s->lfo[j].rate : f == 2u ? s->lfo[j].depth : f == 3u ? s->lfo[j].dest : s->lfo[j].mode;
    } else if (!strcmp(what, "voices"))
        *got = (int)bank_voices();
    else if (!strcmp(what, "chin"))
        *got = set.ch_in;
    else if (!strcmp(what, "viz"))
        *got = ui.viz;
    else if (!strcmp(what, "stepedit"))
        *got = ui.step_edit;
    else if (!strncmp(what, "sknob", 5))     /* sknobSK: step S's knob K (255: free) */
        *got = s->sknob[atoi(what + 5) / 10 % MAXSTEPS][atoi(what + 5) % 10 % 4];
    else if (!strcmp(what, "pat"))
        *got = set.pat;
    else if (!strcmp(what, "patnext"))
        *got = pat_next;
    else if (!strcmp(what, "songlen"))
        *got = set.song_len;
    else if (!strcmp(what, "songon"))
        *got = set.song_on;
    else if (!strncmp(what, "chain", 5))
        *got = set.chain_pat[atoi(what + 5) % NCHAIN];
    else if (!strcmp(what, "songpos"))
        *got = song_pos;
    else if (!strcmp(what, "sound"))
        *got = s->sound;
    else if (!strcmp(what, "family"))
        *got = s->sound / FAMSIZE;
    else if (!strncmp(what, "lock", 4))
        *got = s->lock[atoi(what + 4) & 15];
    else if (!strcmp(what, "songslot")) /* SONGS (0.16): the slot loaded or saved; the chosen slot's packed size, 0 empty */
        *got = set.song_slot;
    else if (!strcmp(what, "songsize")) {
        song_hdr_t h;
        *got = song_cur >= ENTRY_SLOT0 && idm_song_info((int)(song_cur - ENTRY_SLOT0), &h) == 0 ? (int)h.packed : 0;
    } else if (!strcmp(what, "hitsmask"))
        *got = s->hits;
    else if (!strcmp(what, "songdump")) {   /* the chosen slot's packed song, written to $IDM_SONG_DUMP: its bytes */
        const char *path = getenv("IDM_SONG_DUMP");
        FILE *f = fopen(path ? path : "song.bin", "wb");
        uint32_t i, n = 0;
        for (i = 0; i < SONG_PARTS && f; i++) {
            int k = plat_store_load(OBJ_SONG_0 + ((uint32_t)song_cur - ENTRY_SLOT0) * SONG_PARTS + i, song_buf,
                                    PLAT_STORE_MAX);
            if (k <= 0)
                break;
            fwrite(song_buf, 1, (size_t)k, f);
            n += (uint32_t)k;
        }
        if (f)
            fclose(f);
        *got = (int)n;
    } else if (!strcmp(what, "prepk")) {   /* the mix into the master since the last: its peak x100 (resets) */
        *got = (int)(host_pre_pk * 100.0f);
        host_pre_pk = 0.0f;
    } else if (!strcmp(what, "preover")) {   /* samples it drove the master past 0.9 (of 1), since the last (resets) */
        *got = (int)host_pre_over;
        host_pre_over = 0.0f;
    } else if (!strcmp(what, "postover")) {  /* samples past the limiter into the soft clip, since the last (resets) */
        *got = (int)host_post_over;
        host_post_over = 0.0f;
    } else if (!strncmp(what, "prm", 3))   /* prmP: the track's parameter P (0.21) */
        *got = s->ep[atoi(what + 3) & 15];
    else if (!strncmp(what, "slk", 3)) {   /* slkKKPP: step K's own parameter P (255: none) */
        int32_t kp = atoi(what + 3), j = idm_lock_of(s, (uint32_t)(kp / 100) % MAXSTEPS, (uint32_t)(kp % 100) & 15u);
        *got = j < 0 ? 255 : s->sknob[(kp / 100) % MAXSTEPS][j];
    } else if (!strcmp(what, "gendest"))   /* (0.27) GEN: the track's DEST, LOCK, LENGTH, RANGE; its register */
        *got = s->gen_dest;
    else if (!strcmp(what, "genlock"))
        *got = s->gen_lock;
    else if (!strcmp(what, "genlen"))
        *got = s->gen_len;
    else if (!strcmp(what, "genrange"))
        *got = s->gen_range;
    else if (!strcmp(what, "genreg"))
        *got = gen_reg[set.sel];
    else if (!strcmp(what, "genplay"))
        *got = gen_play[set.sel];
    else if (!strcmp(what, "trkpk"))   /* (0.31.1) the selected track's meter, x1000 */
        *got = (int)(trk_peak[set.sel] * 1000.0f);
    else if (!strncmp(what, "songpend", 8))   /* (0.33) the name a SAVE gives: its letter N, as a code (0: none) */
        *got = (unsigned char)song_pend[atoi(what + 8) % (int)SONG_NAME];
    else if (!strcmp(what, "songcurs"))
        *got = song_curs;
    else if (!strcmp(what, "clkpos"))  /* (0.36) where the clock is, in 96ths of a bar since PLAY (the clock in's grain) */
        *got = (int)(((float)bar_n - 1.0f + bar_frac) * 96.0f + 0.5f);
    else if (!strcmp(what, "extbpm"))  /* the clock in's tempo, x10 (0: none) */
        *got = (int)(ext_bpm * 10.0f + 0.5f);
    else if (!strcmp(what, "clkmode"))
        *got = set.clk_out;
    else if (!strcmp(what, "usr"))     /* (0.37) the user sound the track is on (1 + slot; 0 none), the bank's kept */
        *got = idm_usr_ok(s) ? s->usr : 0;
    else if (!strcmp(what, "usercur"))
        *got = user_cur;
    else if (!strncmp(what, "username", 8))   /* (0.37.1) the chosen user sound's letter N, as a code */
        *got = (unsigned char)ubank[user_cur].name[atoi(what + 8) & 7];
    else if (!strcmp(what, "nuser")) {
        uint32_t u;
        *got = 0;
        for (u = 0; u < NUSER; u++)
            *got += ubank[u].used;
    }
    else if (!strcmp(what, "genlocknow"))   /* (0.31) GEN's LOCK and RANGE as played: EVOLVE's LFO on them */
        *got = idm_gen_lock(set.sel);
    else if (!strcmp(what, "genrngnow"))
        *got = idm_gen_rng(set.sel);
    else if (!strcmp(what, "chopmode"))  /* (0.30) CHOP: 0 off, 1 jumped, 2 looped; its keys; the step it played last */
        *got = chop_mode;
    else if (!strcmp(what, "chopab"))
        *got = chop_a * 100 + chop_b;
    else if (!strcmp(what, "lasthit"))
        *got = trk_last[set.sel];
    else if (!strcmp(what, "eng"))
        *got = (int)idm_eng(s);
    else if (!strcmp(what, "pkseq"))     /* (0.24) the PUNCHes the lane holds now */
        *got = (int)punch_seq;
    else if (!strcmp(what, "pkrec"))
        *got = pk_rec;
    else if (!strncmp(what, "pklane", 6))   /* pklaneK: the PUNCH lane's step K, the PUNCHes on (bit i: PUNCH i + 1) */
        *got = (int)idm_lane_mask(&set.trk[0], (uint32_t)atoi(what + 6) & 15u);
    else if (!strncmp(what, "spk", 3))   /* spkN: the song's PUNCH track at its 16th N */
        *got = spk[(uint32_t)atoi(what + 3) % (SPK_BARS * 16u)];
    else if (!strcmp(what, "pkch"))    /* PADS (0.20): PUNCH IN's channel, pad 1's note (0: 36), the USB port a host */
        *got = set.pk_ch;
    else if (!strcmp(what, "pkbase"))
        *got = set.pk_base;
    else if (!strcmp(what, "usbhost"))
        *got = set.usb_host;
    else if (!strcmp(what, "pkpress"))   /* LP's pressure (0 none, else 1 + 0..127) */
        *got = pk_pr[PK_LP];
    else if (!strcmp(what, "punch"))    /* PUNCH (0.14): the keys held (bits), its mode (0 live, 1 repeat, 2 stop) */
        *got = (int)punch_held;
    else if (!strcmp(what, "pkmode"))
        *got = (int)pk.mode;
    else if (!strcmp(what, "snddly"))   /* FX (0.13): the track's sends, CRUSH; the bus's delay time; it ringing, asleep */
        *got = s->snd_dly;
    else if (!strcmp(what, "sndrev"))
        *got = s->snd_rev;
    else if (!strcmp(what, "crushb"))
        *got = s->crush_bits;
    else if (!strcmp(what, "dlytime"))
        *got = set.dly_time;
    else if (!strcmp(what, "fxon"))
        *got = fxb.peak > 0.01f;
    else if (!strcmp(what, "fxasleep"))
        *got = fxb.quiet >= FX_SLEEP;
    else if (!strcmp(what, "hitsnow"))  /* the ring as it plays (0.12: the LFOs on STEPS, FILL, SPEED) */
        *got = (int)idm_count(trk_hitsnow[set.sel]);
    else if (!strcmp(what, "stepsnow"))
        *got = trk_steps[set.sel];
    else if (!strcmp(what, "speednow"))
        *got = trk_speed[set.sel];
    else if (!strcmp(what, "pan"))
        *got = s->pan;
    else if (!strcmp(what, "width"))
        *got = s->width;
    else if (!strcmp(what, "steps"))
        *got = s->steps;
    else if (!strcmp(what, "hits"))
        *got = (int)idm_count(s->hits);
    else if (!strcmp(what, "mask"))
        *got = s->hits;
    else if (!strcmp(what, "warp"))
        *got = s->warp;
    else if (!strcmp(what, "speed"))
        *got = s->speed;
    else if (!strcmp(what, "arot"))
        *got = s->arot;
    else if (!strcmp(what, "chance"))
        *got = s->chance;
    else if (!strcmp(what, "snap"))
        *got = s->snap;
    else if (!strcmp(what, "solo"))
        *got = s->solo;
    else if (!strcmp(what, "mute0"))
        *got = set.trk[0].mute;
    else if (!strcmp(what, "density"))
        *got = set.density;
    else if (!strcmp(what, "t1hits"))
        *got = (int)trk_hits[0];
    else if (!strcmp(what, "seltrighits"))
        *got = (int)trk_hits[set.sel];
    else if (!strncmp(what, "knob", 4))
        *got = s->knob[atoi(what + 4) & 3];
    else
        return 0;
    return 1;
}
#endif
