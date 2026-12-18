/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine SCAPE: the melodic half of the pair. Part of fm1-base's unity build, after the platform: gfx.c (cv_*),
 * announce.c (ann_*) and lib/touch are in scope. Shared with PULSE from core/: the drawing kit (ui.c), the DSP pieces
 * (dsp.h), the LFOs (idm_lfo.c), the FX bus (idm_fx.c) and the MIDI clock follower (idm_clock.c).
 *
 * Eight tracks, stacked as strata (T1 at the bottom); any sound on any track, its label its sound's family:
 *   BASS DRONE AIR CHORD PLUCK LEAD TEXTR PAD. PLAYS: MONO (a step's lowest note), POLY (all its notes), ARP (them,
 *   a 16th a note) or ECHO (another track's, a third up, late).
 * Notes are notes: a step holds up to four, each a semitone above the key's root; a chord is notes stacked. The guard
 * rails: KEY's LOCK keeps the roll to the scale; the keys play the scale's chords (HiChord-style, voiced near the
 * last); SEL + a key stamps a chord of the track's kind (TRIAD 7TH 9TH SUS2 SUS4 ADD9 OPEN QUART CLUSTR FIFTHS);
 * the brain (one chord every track follows: MOVE with it, FIT to it).
 * A step also has HOLD (its length), VEL, RATCHET (1..4 hits), CHANCE, SLIDE and LATE.
 *
 * The buttons, as PULSE's; SELECT turns a context's pages, its button again its next (HOME again: STRATA):
 *   HOME   STRATA (K: KEY SCALE TEMPO FILTER; white keys play the chords), MIXER (white keys mute, black SHATTER's
 *          tracks), KEY (K4 LOCK), BRAIN (LEADS FOLLOWS CHORD ALL), CHANCE (DEPTH WHAT WHO DRIFT: a key rolls),
 *          ARRANGE (SHAPE LENGTH HARMONY PATTERNS: an energy curve), SONG (16 patterns, a chain of 32, as PULSE)
 *   SEQ    the selected track: ROLL (STEP NOTE HOLD VEL: the piano roll), STEP+ (RATCHET CHANCE SLIDE LATE),
 *          LOOP (STEPS RATE OCTAVE PLAYS), GEN (LOCK LENGTH DEST RANGE: TURING, MOTIF, CELLS; ARP opens it)
 *   EDIT   its sound: OSC (ratio/wave/table, index/envmod/position, feedback/reso, filter), EDGE (warp, drive),
 *          VOICE (ENGINE GLIDE CRUSH MUTATE)
 *   ENV    AMP (ATTACK DECAY SUSTAIN RELEASE), PITCH (each note swooping home: PITCH SWOOP)
 *   LFO    LFO (SHAPE RATE DEPTH TARGET), SPRAY (each note its own: SPRAY WIDTH)
 *   FX     FX (DELAY FEEDBK SHATTER FILTER), BREAKS (GAPS LENGTH KEEP FREEZE); there FX toggles SHATTER, held
 *          anywhere it's SHATTER while held
 *   GLO    SONGS (INIT, the demos COLD BROKEN FRACTURE SPLINTER, 8 of your own: K1 one, K2 a name, K3 K4 spell it;
 *          keys 1 2 3 LOAD SAVE CLEAR), CPU
 *   HOME held + a white key: that pattern (A1 .. D4) next, at the bar's end; SEL held too: the playing one copied there
 *   REC: overdub while playing, step entry while stopped; SEL + OCT-/OCT+: undo, redo; OCT-/OCT+: the keys' octave
 *   PLAY the clock (and MIDI clock in: another unit's START, STOP and tempo lead), SAVE keeps everything. */
#include <stddef.h>
#ifdef PLAT_HOST
#include <string.h>
#include <stdlib.h>
#endif
#include "fastmath.h"
#include "ui.c"
#include "dsp.h"
#include "idm_lfo.c"
#include "idm_fx.c"
#include "idm_clock.c"
#include "voice.h"

#define IDM_ROLE "SCAPE"
#define IDM_VERSION "0.14.0 SONGS"
#define NTRACK 8
#define NSTEP 16

/* (text, without the C library's string calls) */
static uint32_t sc_len(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}
static void sc_cpy(char *d, const char *s)
{
    while ((*d++ = *s++) != 0)
        ;
}
static void sc_cat(char *d, const char *s) { sc_cpy(d + sc_len(d), s); }
static int strcmp_s(const char *a, const char *b)
{
    while (*a && *a == *b)
        a++, b++;
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}
#define ROLE_COL_OF(t) TRACK_COLOUR[t]   /* each track its colour (core/ui.c), the same eight as PULSE's */

/* ------------------------------------------------------------------ the theory --- */
enum { T_BASS, T_DRONE, T_GHOST, T_CHORD, T_ARP, T_LEAD, T_TEXTR, T_PAD };
/* the families: what a sound is (a track takes its name from its sound's) */
enum { F_BASS, F_DRONE, F_AIR, F_CHORD, F_PLUCK, F_LEAD, F_TEXTR, F_PAD, NFAM };
static const char *const FAM_NAME[NFAM] = {"BASS", "DRONE", "AIR", "CHORD", "PLUCK", "LEAD", "TEXTR", "PAD"};
/* PLAYS: how a track plays its steps: one note, the chord, the chord as an arpeggio, or an echo of another track's
 * notes (a third up, three 16ths late) */
enum { PL_MONO, PL_POLY, PL_ARP, PL_ECHO };   /* (PL_ECHO + u: echoes track u) */
#define NPLAYS (PL_ECHO + NTRACK)
static const float ROLE_PAN[NTRACK] = {0.0f, 0.0f, 0.35f, -0.2f, 0.3f, -0.1f, -0.4f, 0.15f};
static const float ROLE_GAIN[NTRACK] = {1.7f, 1.0f, 1.0f, 1.2f, 1.2f, 1.0f, 1.0f, 1.0f};   /* (the mix's shape at
                                          * equal levels: the bass forward) */
static const float ROLE_DETUNE[NTRACK] = {0.0f, 4.0f, 0.0f, 3.0f, 0.0f, 0.0f, 0.0f, 7.0f};   /* cents, poly notes */

#define NSCALE 8
static const uint8_t SCALE[NSCALE][7] = {
    {0, 2, 4, 5, 7, 9, 11},              /* MAJOR */
    {0, 2, 3, 5, 7, 8, 10},              /* MINOR */
    {0, 2, 3, 5, 7, 9, 10},              /* DORIAN */
    {0, 1, 3, 5, 7, 8, 10},              /* PHRYGIAN */
    {0, 2, 4, 6, 7, 9, 11},              /* LYDIAN */
    {0, 2, 4, 5, 7, 9, 10},              /* MIXOLYDIAN */
    {0, 2, 3, 5, 7, 8, 11},              /* HARMONIC MINOR */
    {0, 1, 3, 5, 6, 8, 10},              /* LOCRIAN */
};
static const char *const SCALE_NAME[NSCALE] = {"MAJOR", "MINOR", "DORIAN", "PHRYG", "LYDIAN", "MIXO", "HARMIN",
                                               "LOCRIAN"};
static const char *const SCALE_ABBR[NSCALE] = {"MAJ", "MIN", "DOR", "PHR", "LYD", "MIX", "HMN", "LOC"};
static const char *const NOTE_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/* a step's COLOUR: its chord as scale steps up from the degree (99: none) */
#define NCOLOUR 11
static const int8_t COLOUR[NCOLOUR][4] = {
    {0, 99, 99, 99},                     /* NOTE */
    {0, 2, 4, 99},                       /* TRIAD */
    {0, 2, 4, 6},                        /* 7TH */
    {0, 4, 6, 8},                        /* 9TH: the root, fifth, seventh and ninth (the jazzier) */
    {0, 1, 4, 99},                       /* SUS2 */
    {0, 3, 4, 99},                       /* SUS4 */
    {0, 2, 4, 8},                        /* ADD9 (the brighter) */
    {0, 4, 9, 99},                       /* OPEN: root, fifth, tenth */
    {0, 3, 6, 9},                        /* QUART: stacked fourths (the colder) */
    {0, 1, 2, 99},                       /* CLUSTR: three neighbours */
    {0, 4, 8, 99},                       /* FIFTHS: stacked fifths */
};
static const char *const COLOUR_NAME[NCOLOUR] = {"NOTE", "TRIAD", "7TH", "9TH", "SUS2", "SUS4", "ADD9", "OPEN",
                                                 "QUART", "CLUSTR", "FIFTHS"};

#define NRATE 5
static const uint8_t RATE16[NRATE] = {1, 2, 4, 8, 16};    /* 16ths a step */
static const char *const RATE_NAME[NRATE] = {"1/16", "1/8", "1/4", "1/2", "1/1"};

static const char *const ENGINE_NAME[NENGINE] = {"FM", "VA", "WT"};
static const char *const WARP_NAME[NWARP] = {"BEND", "SYNC", "MIRROR", "FOLD"};
#define NTABLE 8
static const char *const TABLE_NAME[NTABLE] = {"GLASS", "SHARD", "VOX", "SYNC", "FOLD", "DIGI", "FMX", "NOISE"};
enum { LT_FILTER, LT_TIMBRE, LT_PITCH, LT_NOTES, NLTARGET };
static const char *const LTARGET_NAME[NLTARGET] = {"FILTER", "TIMBRE", "PITCH", "NOTES"};
static const char *const LSHAPE_NAME[NSHAPE] = {"SINE", "TRI", "SAW UP", "SAW DN", "SQUARE", "S+H", "DRIFT"};

/* ------------------------------------------------------------------ settings --- */
enum { SN_RATIO, SN_INDEX, SN_ATTACK, SN_RELEASE, SN_FEEDBK, SN_DECAY, SN_SUSTAIN, SN_FILTER, NSND };
static const uint8_t OSC_IDX[4] = {SN_RATIO, SN_INDEX, SN_FEEDBK, SN_FILTER};   /* EDIT OSC's four */
static const uint8_t AMP_IDX[4] = {SN_ATTACK, SN_DECAY, SN_SUSTAIN, SN_RELEASE};   /* ENV AMP's four */
static const char *const SND_NAME[NENGINE][NSND] = {
    {"RATIO", "INDEX", "ATTACK", "RELEASE", "FEEDBK", "DECAY", "SUSTAIN", "FILTER"},
    {"WAVE", "ENVMOD", "ATTACK", "RELEASE", "RESO", "DECAY", "SUSTAIN", "CUTOFF"},
    {"TABLE", "POS", "ATTACK", "RELEASE", "RESO", "DECAY", "SUSTAIN", "CUTOFF"},
};
typedef struct {
    uint8_t on, n;                       /* n: its notes, 1..4 (kept while it's off: a rest remembers) */
    int8_t note[4];                      /* each a note: semitones above the key's root, at the track's octave; low to
                                          * high, none twice (notes are notes: a chord is notes stacked) */
    uint8_t gate, vel, rat, chance;      /* gate in steps; rat: hits in the step, 1..4; chance: 0..100 % */
    uint8_t slide, late;                 /* late: eighths of a 16th behind the grid, 0..7 */
    uint8_t rsv;
} step_t;
#define NPAT 16                          /* patterns A1 .. D4 (as PULSE) */
#define NCHAIN 32                        /* the song's chain: up to 32 entries */
typedef struct {
    step_t st[NSTEP];
    uint8_t len, rate, oct, level, mute, send, brush, engine;   /* brush: the COLOUR the keys play and write */
    uint8_t glide, crush, mutate, lshape;
    int8_t lrate, ldepth;
    uint8_t ltarget, wtype, wamt, wmove, drive, shin, preset, fam;   /* fam: its sound's family (its name, its form) */
    uint8_t plays, trim, follow, rsv2;   /* PLAYS: PL_MONO .. PL_ECHO + u; trim: its sound's level (32: as is);
                                          * follow: how it follows the brain's chord (FL_*) */   /* shin: SHATTER takes this track (the mixer's
                                          * black keys); preset: the sound PRESET last gave it (NOPRESET: its own) */
    /* EDGE: the warp, its amount; MOVE: the envelope to
                                          * the table's position; DRIVE */
    uint8_t snd[NSND];
} track_t;
typedef struct {
    uint32_t magic;
    track_t trk[NTRACK];
    uint8_t bpm, key, scale, cutoff, sel, scene, dly, dfb;   /* dly: the delay's time, in 16ths (1..4); dfb its feedback */
    uint8_t shatter, sh_on, lead, pat;  /* SHATTER: how much; on (the FX button: a tap toggles, a hold is momentary);
                                          * lead: what the brain follows (LD_*); pat: the pattern playing */
    uint8_t song_len, song_on, lock, song_at;   /* SONG: the chain's length; on: PLAY runs the chain; lock: notes kept
                                          * to the scale (KEY's LOCK: on to start); song_at: GLO SONGS' entry last
                                          * loaded or saved (255: none) */
    uint8_t chain_pat[NCHAIN], chain_rep[NCHAIN], chain_chord[NCHAIN];   /* each entry: its pattern, its bars
                                          * (1..16), its chord for the brain (0: leave it; 1..7: i..vii) */
} settings_t;
#define SET_MAGIC 0x5343410Cu            /* "SCA" 12: notes are notes */
static settings_t set;
static uint8_t set_dirty;
/* THE BRAIN: one chord the tracks follow. LEADS: the keys you play (each a chord, held till the next), or a track's
 * steps as they come round (the keys still take over while held). Each track FOLLOWS: OFF as written; MOVE its
 * pattern moves with the chord (written in i: key 5 takes it all up to v, in the scale); FIT each note to the
 * chord's nearest tone (a chord track: the chord itself, in its register); BOTH moves, then fits */
enum { LD_OFF, LD_KEYS, LD_TRACK };      /* lead: LD_TRACK + t: track t leads */
#define NLEAD (LD_TRACK + NTRACK)
enum { FL_OFF, FL_MOVE, FL_FIT, FL_BOTH, NFOLLOW };   /* (bits: 1 moves, 2 fits) */
static const char *const FOLLOW_NAME[NFOLLOW] = {"OFF", "MOVE", "FIT", "BOTH"};
static volatile int8_t br_deg = -1;      /* the chord: its degree 0..6 in the scale (-1: none yet, all as written) */
static volatile uint8_t br_col = 1;      /* its COLOUR (a NOTE counts as a triad) */
static volatile uint32_t br_keys;        /* the keys holding it (a leading track waits while they do) */
static volatile uint8_t br_new;          /* (the screen: it changed) */
static void brain_set(int32_t deg, uint32_t colour)
{
    int8_t d = (int8_t)(((deg % 7) + 7) % 7);
    uint8_t c = (uint8_t)(colour ? colour : 1u);
    if (d != br_deg || c != br_col)
        br_new = 1;
    br_deg = d, br_col = c;
}
static int trk_poly(uint32_t t) { return set.trk[t].plays == PL_POLY || set.trk[t].plays == PL_ARP; }
static int trk_echo_of(uint32_t t) { return set.trk[t].plays >= PL_ECHO ? (int)set.trk[t].plays - PL_ECHO : -1; }

static int step_ok(const step_t *s)
{
    uint32_t i;
    if (!s->n && !s->on && s->gate >= 1u && s->rat >= 1u)   /* (a step never written: no notes yet) */
        return s->gate <= NSTEP && s->rat <= 4u && s->chance <= 100u && s->slide <= 1u && s->late <= 7u;
    if (s->n < 1u || s->n > 4u || s->on > 1u || s->gate < 1u || s->gate > NSTEP || s->rat < 1u || s->rat > 4u
        || s->chance > 100u || s->slide > 1u || s->late > 7u)
        return 0;
    for (i = 0; i < s->n; i++)
        if (s->note[i] < -48 || s->note[i] > 60 || (i && s->note[i] <= s->note[i - 1u]))
            return 0;
    return 1;
}

/* PATTERNS: sixteen, A1 .. D4 as PULSE's, each every track's steps, length and rate (the sounds, the mix and the
 * brain stay the song's). The tracks hold the one playing; the others wait here. HOME's SONG page chains them */
typedef struct {
    step_t st[NSTEP];
    uint8_t len, rate;
} lane_t;
static lane_t pat[NPAT][NTRACK];
static uint32_t pat_saved[NPAT];         /* each one's checksum as last saved (SAVE writes only what changed) */
static volatile int8_t pat_next = -1;    /* the pattern queued for the bar's end (-1: none) */
static volatile uint8_t song_pos, song_rep, song_started, song_from;   /* song_from: the entry PLAY starts at */
static uint8_t undo_reset = 1;
static void lane_from(lane_t *l, const track_t *k)
{
    memcpy(l->st, k->st, sizeof l->st);
    l->len = k->len, l->rate = k->rate;
}
static void lane_to(track_t *k, const lane_t *l)
{
    memcpy(k->st, l->st, sizeof k->st);
    k->len = l->len, k->rate = l->rate;
}
static void pat_name(char *b, uint32_t n)   /* "A1" .. "D4" */
{
    b[0] = (char)('A' + n / 4u), b[1] = (char)('1' + n % 4u), b[2] = 0;
}
static void lane_blank(lane_t *l, uint32_t rate)
{
    uint32_t i;
    memset(l, 0, sizeof *l);
    l->len = NSTEP, l->rate = (uint8_t)rate;
    for (i = 0; i < NSTEP; i++)
        l->st[i].gate = 1, l->st[i].vel = 100, l->st[i].rat = 1, l->st[i].chance = 100;
}
static int lane_ok(const lane_t *l);
static void pat_reset_all(void)          /* (a scene) pattern 1 its steps, the rest empty, at each track's rate */
{
    uint32_t p, t;
    for (p = 0; p < NPAT; p++)
        for (t = 0; t < NTRACK; t++) {
            if (p == 0u)
                lane_from(&pat[p][t], &set.trk[t]);
            else
                lane_blank(&pat[p][t], set.trk[t].rate);
        }
    set.pat = 0;
    pat_next = -1;
    memset(pat_saved, 0, sizeof pat_saved);
}

static int idm_settings_ok(void)
{
    uint32_t t, i;
    if (set.magic != SET_MAGIC || set.bpm < 40u || set.bpm > 200u || set.key > 11u || set.scale >= NSCALE
        || set.cutoff > 127u || set.sel >= NTRACK || set.dly < 1u || set.dly > 4u || set.dfb > 127u
        || set.shatter > 127u || set.sh_on > 1u || set.lead >= NLEAD)
        return 0;
    for (t = 0; t < NTRACK; t++) {
        const track_t *k = &set.trk[t];
        if (k->len < 1u || k->len > NSTEP || k->rate >= NRATE || k->oct > 7u || k->level > 127u || k->send > 127u
            || k->brush >= NCOLOUR || k->engine >= NENGINE || k->glide > 127u || k->crush > 127u || k->mutate > 127u
            || k->lshape >= NSHAPE || k->lrate < LFO_RATE_MIN || k->lrate > LFO_RATE_MAX || k->ldepth < -63
            || k->ldepth > 63 || k->ltarget >= NLTARGET || k->wtype >= NWARP || k->wamt > 127u || k->wmove > 127u
            || k->drive > 127u || k->shin > 1u || k->trim == 0u || k->fam >= NFAM || k->plays >= NPLAYS || k->plays == PL_ECHO + t
            || k->follow >= NFOLLOW)
            return 0;
        for (i = 0; i < NSND; i++)
            if (k->snd[i] > 127u)
                return 0;
        for (i = 0; i < NSTEP; i++)
            if (!step_ok(&k->st[i]))
                return 0;
    }
    if (set.pat >= NPAT || set.song_len > NCHAIN || set.song_on > 1u || set.lock > 1u)
        return 0;
    for (i = 0; i < NCHAIN; i++)
        if (set.chain_pat[i] >= NPAT || set.chain_rep[i] < 1u || set.chain_rep[i] > 16u || set.chain_chord[i] > 7u)
            return 0;
    return 1;
}

static int lane_ok(const lane_t *l)
{
    uint32_t i;
    if (l->len < 1u || l->len > NSTEP || l->rate >= NRATE)
        return 0;
    for (i = 0; i < NSTEP; i++)
        if (!step_ok(&l->st[i]))
            return 0;
    return 1;
}
static int32_t trk_base(uint32_t t) { return 12 * ((int32_t)set.trk[t].oct + 1); }



/* ---- notes: each a semitone above the key's root (at the track's octave); the scale's degrees reach them ---- */
static int32_t abs32(int32_t a) { return a < 0 ? -a : a; }
static int32_t idiv(int32_t a, int32_t b) { return a >= 0 ? a / b : -((b - 1 - a) / b); }
static int32_t deg_semi(int32_t p)       /* a degree (0: the root; 7: its octave) to its semitone */
{
    int32_t o = idiv(p, 7);
    return 12 * o + (int32_t)SCALE[set.scale][p - 7 * o];
}
static int32_t semi_deg(int32_t sm, int32_t *rem)   /* a semitone to its degree (the one at or below it) and what's left */
{
    int32_t o = idiv(sm, 12), r = sm - 12 * o, i = 6;
    while (i > 0 && (int32_t)SCALE[set.scale][i] > r)
        i--;
    if (rem)
        *rem = r - (int32_t)SCALE[set.scale][i];
    return 7 * o + i;
}
static int32_t semi_shift(int32_t sm, int32_t d)   /* a note moved d degrees along the scale (off it: as far off) */
{
    int32_t rem, p = semi_deg(sm, &rem);
    return deg_semi(p + d) + rem;
}
static int semi_in(int32_t sm)
{
    int32_t rem;
    semi_deg(sm, &rem);
    return !rem;
}
static int32_t semi_snap(int32_t sm)     /* the scale's nearest (a tie: below) */
{
    int32_t rem, p = semi_deg(sm, &rem), lo = deg_semi(p), hi = deg_semi(p + 1);
    return !rem ? sm : sm - lo <= hi - sm ? lo : hi;
}
static void step_tidy(step_t *s)         /* low to high, none twice, four at most */
{
    uint32_t i, j, n = 0;
    int8_t v[4];
    for (i = 0; i < s->n && i < 4u; i++) {
        int8_t x = (int8_t)clamp(s->note[i], -48, 60);
        for (j = n; j > 0 && v[j - 1u] > x; j--)
            v[j] = v[j - 1u];
        v[j] = x;
        n++;
    }
    s->n = 0;
    for (i = 0; i < n; i++)
        if (!s->n || v[i] != s->note[s->n - 1u])
            s->note[s->n++] = v[i];
    if (!s->n)
        s->note[0] = 0, s->n = 1;
}
static int step_toggle(step_t *s, int32_t sm)   /* a note in the step, or out (the last one stays: a rest instead);
                                          * 1: it went in */
{
    uint32_t i;
    for (i = 0; i < s->n; i++)
        if (s->note[i] == sm) {
            if (s->n == 1u) {
                s->on = 0;
                return 0;
            }
            for (; i + 1u < s->n; i++)
                s->note[i] = s->note[i + 1u];
            s->n--;
            return 0;
        }
    if (!s->on)                          /* (a rest: this note alone) */
        s->n = 0;
    s->on = 1;
    if (s->n < 4u)
        s->note[s->n++] = (int8_t)sm;
    else
        s->note[3] = (int8_t)sm;
    step_tidy(s);
    return 1;
}

/* a chord stamped into a step: degree deg's chord of the colour, in the scale; a chord track all of it, voiced near
 * where its last chord sat (the voices moving the least they can); a single-note track its root */
static float trk_centre[NTRACK];         /* (a track's last chord: where the next is voiced near) */
static void step_stamp(uint32_t t, step_t *s, int32_t deg, uint32_t colour, int poly)
{
    const int8_t *sh = COLOUR[poly ? colour : 0];
    float c = trk_centre[t] != 0.0f ? trk_centre[t] : 7.0f - (float)set.key, sum = 0.0f;
    uint32_t i;
    s->n = 0;
    for (i = 0; i < 4u && sh[i] != 99; i++) {
        int32_t note = deg_semi(deg + sh[i]);
        if (poly) {                      /* (each to the octave nearest the centre) */
            while ((float)note - c > 6.0f)
                note -= 12;
            while (c - (float)note > 6.0f)
                note += 12;
        }
        s->note[s->n++] = (int8_t)clamp(note, -48, 60);
    }
    step_tidy(s);
    for (i = 1; i < s->n; i++)           /* (stacked: none folded under the one below) */
        if (s->note[i] <= s->note[i - 1u])
            s->note[i] = (int8_t)(s->note[i] + 12);
    for (i = 0; i < s->n; i++)
        sum += (float)s->note[i];
    if (poly) {                          /* the centre follows, held near the track's own register */
        float home = 7.0f - (float)set.key;
        c += (sum / (float)s->n - c) * 0.6f;
        trk_centre[t] = fm_clampf(c, home - 5.0f, home + 5.0f);
    }
    s->on = 1;
}
static uint32_t step_colour(const step_t *s, int32_t *root)   /* the chord a step's notes make, and its root (a
                                          * degree): each note tried as the root, the kind whose tones they all are */
{
    int32_t d[4], c, i, j, r, n = (int32_t)s->n;
    for (i = 0; i < n; i++)
        d[i] = semi_deg(s->note[i], 0);
    if (root)
        *root = d[0];
    if (n < 2)
        return 1u;
    for (c = 1; c < NCOLOUR; c++)        /* (the plainest kinds first) */
        for (r = 0; r < n; r++) {
            int ok = 1;
            for (i = 0; i < n && ok; i++) {
                int in = 0, x = ((d[i] - d[r]) % 7 + 7) % 7;
                for (j = 0; j < 4 && COLOUR[c][j] != 99; j++)
                    in |= COLOUR[c][j] % 7 == x;
                ok = in;
            }
            if (ok) {
                if (root)
                    *root = d[r];
                return (uint32_t)c;
            }
        }
    return 1u;
}

/* the notes a step plays (semitones from the key's root): moved dsh degrees along the scale (MUTATE, the LFO, GEN),
 * turned upside down about inv (MOTIF; NOINV: not), then as the brain has it: MOVEd with its chord (the nearer way),
 * FIT to its tones. A single-note track: the lowest alone. Returns how many */
#define NOINV (-1000)
static void step_xform(step_t *s, int32_t dsh, int32_t inv)   /* a step's notes moved dsh degrees (turned about inv) */
{
    uint32_t i;
    for (i = 0; i < s->n; i++) {
        int32_t v = s->note[i];
        if (inv != NOINV)
            v = 2 * inv - v;
        s->note[i] = (int8_t)clamp(semi_shift(v, dsh), -48, 60);
    }
    step_tidy(s);
}
static int32_t brain_tone(int32_t sm)    /* the brain's chord's nearest tone */
{
    const int8_t *sh = COLOUR[br_col];
    int32_t best = sm, bd = 99, k, j;
    for (j = 0; j < 4 && sh[j] != 99; j++)
        for (k = -2; k <= 3; k++) {
            int32_t c = deg_semi(br_deg + sh[j] + 7 * k), d = c > sm ? c - sm : sm - c;
            if (d < bd || (d == bd && c < best))
                bd = d, best = c;
        }
    return best;
}
static uint32_t step_play(uint32_t t, const step_t *s, int32_t dsh, int32_t inv, int32_t *out)
{
    const track_t *k = &set.trk[t];
    uint32_t i, j, n = trk_poly(t) ? s->n : 1u;
    int follow = set.lead && br_deg >= 0 && k->follow && set.lead != LD_TRACK + t;
    int32_t mv = 0;
    if (follow && (k->follow & FL_MOVE)) {   /* MOVE: the whole of it by the chord's degree, up or down, the nearer */
        int32_t up = semi_shift(s->note[0], br_deg) - s->note[0], dn = semi_shift(s->note[0], br_deg - 7) - s->note[0];
        mv = up <= -dn ? br_deg : br_deg - 7;
    }
    for (i = 0; i < n; i++) {
        int32_t v = s->note[i];
        if (inv != NOINV)
            v = 2 * inv - v;
        v = semi_shift(v, dsh + mv);
        if (follow && (k->follow & FL_FIT))
            v = brain_tone(v);
        out[i] = clamp(v, -48, 72);
    }
    for (i = 1; i < n; i++)              /* low to high, none twice */
        for (j = i; j > 0 && out[j] < out[j - 1u]; j--) {
            int32_t x = out[j];
            out[j] = out[j - 1u], out[j - 1u] = x;
        }
    for (i = 1, j = 1; i < n; i++)
        if (out[i] != out[j - 1u])
            out[j++] = out[i];
    return n ? j : 0u;
}

/* --------------------------------------------------------------- the scenes --- */
/* Four to start from, each its own corner of the sound (GLO DEMOS):
 *   COLD      E Phrygian: metallic FM cells of 5 and 7 turning against the bar, a dark resonant VA bass that slides,
 *             fourths for chords, crushed noise for a texture
 *   BROKEN    A Dorian: a 101-ish lead that slides and ratchets, a bass that leaps octaves, a bright FM arp in bursts,
 *             ninths and open chords planing, much mutation
 *   FRACTURE  C# Locrian at 138, shards: wavetable bursts synced and folded and driven, clusters, a bass that snarls
 *             and slides, crushed noise in fours, and SHATTER breaking the whole of it up
 *   SPLINTER  F minor at 126: comet sweeps, gaps, frozen grains and a bass that moves */
#define NSCENE 5                         /* (with INIT: nothing written) */
static const char *const SCENE_NAME[NSCENE] = {"INIT", "COLD", "BROKEN", "FRACTURE", "SPLINTER"};

static void trk_sound(uint32_t t, uint32_t engine, uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint8_t e, uint8_t f,
                      uint8_t g, uint8_t h)
{
    track_t *k = &set.trk[t];
    k->engine = (uint8_t)engine;
    k->snd[0] = a, k->snd[1] = b, k->snd[2] = c, k->snd[3] = d;
    k->snd[4] = e, k->snd[5] = f, k->snd[6] = g, k->snd[7] = h;
}
static void trk_seq(uint32_t t, uint32_t rate, uint32_t len, uint32_t oct, uint32_t level, uint32_t send)
{
    track_t *k = &set.trk[t];
    k->rate = (uint8_t)rate, k->len = (uint8_t)len, k->oct = (uint8_t)oct, k->level = (uint8_t)level;
    k->send = (uint8_t)send;
}
static void trk_motion(uint32_t t, uint32_t shape, int32_t rate, int32_t depth, uint32_t target)
{
    track_t *k = &set.trk[t];
    k->lshape = (uint8_t)shape, k->lrate = (int8_t)rate, k->ldepth = (int8_t)depth, k->ltarget = (uint8_t)target;
}
static void trk_voice(uint32_t t, uint32_t glide, uint32_t crush, uint32_t mutate)
{
    track_t *k = &set.trk[t];
    k->glide = (uint8_t)glide, k->crush = (uint8_t)crush, k->mutate = (uint8_t)mutate;
}
static void trk_edge(uint32_t t, uint32_t wtype, uint32_t wamt, uint32_t wmove, uint32_t drive)
{
    track_t *k = &set.trk[t];
    k->wtype = (uint8_t)wtype, k->wamt = (uint8_t)wamt, k->wmove = (uint8_t)wmove, k->drive = (uint8_t)drive;
}
static step_t *st_set(uint32_t t, uint32_t i, uint32_t deg, uint32_t colour, uint32_t gate)
{
    step_t *s = &set.trk[t].st[i];
    step_stamp(t, s, (int32_t)deg, colour, trk_poly(t));   /* (the scene's chords stamped, voiced as they go) */
    s->gate = (uint8_t)gate;
    if (trk_poly(t) && colour)
        set.trk[t].brush = (uint8_t)colour;
    return s;
}
#define ST(t, i, d, c, g) st_set(t, i, d, c, g)
#define RAT(t, i, r) (set.trk[t].st[i].rat = (r))
#define SLIDE(t, i) (set.trk[t].st[i].slide = 1)
#define LATE(t, i, l) (set.trk[t].st[i].late = (l))
#define CHANCE(t, i, c) (set.trk[t].st[i].chance = (c))
#define VEL(t, i, v) (set.trk[t].st[i].vel = (v))
enum { C_NOTE, C_TRIAD, C_7TH, C_9TH, C_SUS2, C_SUS4, C_ADD9, C_OPEN, C_QUART, C_CLUSTR, C_FIFTHS };

static const uint8_t DEF_PLAYS[NTRACK] = {PL_MONO, PL_POLY, PL_ECHO + T_LEAD, PL_POLY, PL_ARP, PL_MONO, PL_MONO, PL_POLY};
static void scene_clear(void)
{
    uint32_t t, i;
    uint8_t sel = set.sel;
    memset(&set, 0, sizeof set);
    set.magic = SET_MAGIC;
    set.cutoff = 127;
    set.sel = sel;
    set.dly = 3;
    set.dfb = 48;
    set.lead = LD_KEYS;
    set.lock = 1;
    br_deg = -1;
    for (t = 0; t < NCHAIN; t++)
        set.chain_rep[t] = 1;
    for (t = 0; t < NTRACK; t++) {
        track_t *k = &set.trk[t];
        k->len = 16, k->rate = 0, k->oct = 4, k->level = 90, k->send = 30;
        k->lrate = 2, k->ltarget = LT_FILTER, k->shin = 1;
        k->fam = (uint8_t)t;
        k->plays = DEF_PLAYS[t];
        k->trim = 32;
        k->follow = FL_MOVE;
        for (i = 0; i < NSTEP; i++) {
            step_t *s = &k->st[i];
            s->gate = 1, s->vel = 100, s->rat = 1, s->chance = 100;
        }
    }
}

static void scene_cold(void)            /* E Phrygian, 116 */
{
    uint32_t i;
    static const uint8_t LEAD5[5] = {7, 8, 10, 7, 11};
    set.bpm = 116, set.key = 4, set.scale = 3, set.dly = 3, set.shatter = 30;
    /*         engine  RATIO/WAVE INDEX/ENV ATT REL FB/RESO DECAY SUS FILT/CUT */
    trk_sound(T_BASS, E_VA, 10, 70, 0, 26, 92, 34, 30, 30);        /* a dark saw, resonant, the envelope's snap */
    trk_seq(T_BASS, 0, 7, 1, 118, 0);
    trk_voice(T_BASS, 40, 0, 20);
    ST(T_BASS, 0, 0, 0, 2);
    ST(T_BASS, 2, 0, 0, 1);
    SLIDE(T_BASS, 2);
    ST(T_BASS, 3, 1, 0, 1);
    SLIDE(T_BASS, 3);
    ST(T_BASS, 5, 7, 0, 1);
    VEL(T_BASS, 5, 80);
    trk_motion(T_BASS, LS_DRIFT, -1, 30, LT_FILTER);

    trk_sound(T_LEAD, E_FM, 56, 70, 0, 30, 30, 24, 0, 96);         /* metal: ratio 3.5, the index snapping shut */
    trk_seq(T_LEAD, 0, 5, 5, 88, 40);
    trk_voice(T_LEAD, 0, 30, 62);
    for (i = 0; i < 5u; i++)
        ST(T_LEAD, i, LEAD5[i], 0, 1);
    CHANCE(T_LEAD, 3, 60);
    RAT(T_LEAD, 4, 2);
    trk_motion(T_LEAD, LS_SH, 3, 34, LT_TIMBRE);

    trk_sound(T_ARP, E_FM, 88, 60, 0, 22, 14, 20, 0, 90);          /* ratio 6: glass, very short */
    trk_seq(T_ARP, 1, 7, 4, 72, 60);
    trk_voice(T_ARP, 0, 0, 46);
    ST(T_ARP, 0, 0, C_QUART, 2);
    ST(T_ARP, 4, 3, C_QUART, 2);
    trk_motion(T_ARP, LS_SH, 4, 63, LT_NOTES);

    trk_sound(T_CHORD, E_VA, 40, 50, 0, 30, 60, 30, 10, 44);        /* fourths, stabbed, a Polysix's bite */
    trk_seq(T_CHORD, 1, 11, 4, 74, 50);
    trk_voice(T_CHORD, 0, 0, 0);
    ST(T_CHORD, 0, 0, C_QUART, 1);
    ST(T_CHORD, 3, 1, C_QUART, 1);
    LATE(T_CHORD, 3, 3);
    ST(T_CHORD, 7, 5, C_QUART, 2);
    trk_motion(T_CHORD, LS_TRI, -2, 40, LT_FILTER);

    trk_sound(T_TEXTR, E_FM, 40, 30, 0, 18, 127, 16, 0, 110);      /* crushed noise, ticking */
    trk_seq(T_TEXTR, 0, 13, 6, 60, 30);
    trk_voice(T_TEXTR, 0, 96, 60);
    ST(T_TEXTR, 0, 12, 0, 1);
    ST(T_TEXTR, 3, 9, 0, 1);
    RAT(T_TEXTR, 3, 3);
    ST(T_TEXTR, 6, 13, 0, 1);
    ST(T_TEXTR, 9, 10, 0, 1);
    RAT(T_TEXTR, 9, 4);
    CHANCE(T_TEXTR, 9, 50);
    trk_motion(T_TEXTR, LS_SH, 5, 50, LT_PITCH);

    trk_sound(T_PAD, E_VA, 0, 20, 100, 100, 70, 100, 100, 24);     /* a cluster under it all, filter wandering */
    trk_seq(T_PAD, 4, 2, 3, 46, 70);
    ST(T_PAD, 0, 0, C_CLUSTR, 2);
    trk_motion(T_PAD, LS_DRIFT, -2, 50, LT_FILTER);

    trk_sound(T_GHOST, E_FM, 32, 30, 0, 40, 40, 30, 0, 70);
    trk_seq(T_GHOST, 0, 16, 5, 52, 90);
    trk_voice(T_GHOST, 0, 50, 0);

    trk_sound(T_DRONE, E_FM, 8, 40, 110, 110, 60, 110, 110, 40);
    trk_seq(T_DRONE, 4, 4, 2, 40, 40);
    trk_motion(T_DRONE, LS_DRIFT, -3, 30, LT_TIMBRE);
    ST(T_DRONE, 0, 0, C_FIFTHS, 4);
    set.sel = T_LEAD;
}

static void scene_broken(void)          /* A Dorian, 104 */
{
    set.bpm = 104, set.key = 9, set.scale = 2, set.dly = 2, set.shatter = 40;
    trk_sound(T_LEAD, E_VA, 80, 64, 0, 30, 70, 40, 40, 50);        /* the 101: a square, resonant, sliding */
    trk_seq(T_LEAD, 0, 16, 4, 92, 40);
    trk_voice(T_LEAD, 30, 0, 40);
    ST(T_LEAD, 0, 7, 0, 1);
    ST(T_LEAD, 2, 9, 0, 1);
    SLIDE(T_LEAD, 2);
    ST(T_LEAD, 3, 11, 0, 1);
    RAT(T_LEAD, 3, 3);
    ST(T_LEAD, 6, 4, 0, 2);
    ST(T_LEAD, 8, 8, 0, 1);
    SLIDE(T_LEAD, 8);
    ST(T_LEAD, 9, 6, 0, 1);
    SLIDE(T_LEAD, 9);
    ST(T_LEAD, 11, 13, 0, 1);
    RAT(T_LEAD, 11, 2);
    ST(T_LEAD, 13, 9, 0, 2);
    LATE(T_LEAD, 13, 2);
    trk_motion(T_LEAD, LS_TRI, 1, 36, LT_FILTER);

    trk_sound(T_BASS, E_VA, 20, 50, 0, 20, 50, 30, 50, 36);         /* a saw and its sub, leaping */
    trk_seq(T_BASS, 0, 12, 1, 120, 0);
    trk_voice(T_BASS, 24, 0, 24);
    ST(T_BASS, 0, 0, 0, 1);
    ST(T_BASS, 1, 7, 0, 1);
    ST(T_BASS, 3, 0, 0, 1);
    ST(T_BASS, 5, 4, 0, 1);
    SLIDE(T_BASS, 5);
    ST(T_BASS, 6, 3, 0, 1);
    SLIDE(T_BASS, 6);
    ST(T_BASS, 8, 7, 0, 1);
    RAT(T_BASS, 8, 2);
    ST(T_BASS, 10, 5, 0, 1);

    trk_sound(T_ARP, E_FM, 32, 64, 0, 26, 30, 22, 0, 100);         /* ratio 2: hollow, bright, in bursts */
    trk_seq(T_ARP, 0, 16, 5, 70, 50);
    trk_voice(T_ARP, 0, 0, 50);
    ST(T_ARP, 0, 0, C_9TH, 3);
    RAT(T_ARP, 0, 1);
    ST(T_ARP, 6, 3, C_9TH, 2);
    ST(T_ARP, 10, 5, C_ADD9, 4);
    trk_motion(T_ARP, LS_SH, 4, 40, LT_NOTES);

    trk_sound(T_CHORD, E_VA, 30, 40, 2, 40, 40, 40, 30, 60);       /* ninths and open chords, planing */
    trk_seq(T_CHORD, 1, 8, 4, 70, 50);
    ST(T_CHORD, 0, 0, C_9TH, 1);
    ST(T_CHORD, 3, 6, C_9TH, 1);
    RAT(T_CHORD, 3, 2);
    ST(T_CHORD, 4, 5, C_OPEN, 2);
    ST(T_CHORD, 7, 3, C_9TH, 1);
    LATE(T_CHORD, 7, 4);
    trk_motion(T_CHORD, LS_SINE, -1, 30, LT_FILTER);

    trk_sound(T_GHOST, E_FM, 16, 30, 0, 30, 20, 30, 10, 70);
    trk_seq(T_GHOST, 0, 16, 5, 50, 90);

    trk_sound(T_TEXTR, E_FM, 72, 40, 0, 14, 110, 14, 0, 118);      /* clicks */
    trk_seq(T_TEXTR, 0, 7, 6, 56, 20);
    trk_voice(T_TEXTR, 0, 70, 80);
    ST(T_TEXTR, 1, 10, 0, 1);
    RAT(T_TEXTR, 1, 4);
    ST(T_TEXTR, 4, 13, 0, 1);
    CHANCE(T_TEXTR, 4, 60);

    trk_sound(T_PAD, E_VA, 10, 10, 90, 90, 20, 90, 90, 40);
    trk_seq(T_PAD, 4, 2, 4, 34, 70);
    ST(T_PAD, 0, 0, C_SUS2, 1);
    ST(T_PAD, 1, 3, C_SUS2, 1);
    trk_motion(T_PAD, LS_SINE, -1, 40, LT_TIMBRE);
    set.sel = T_LEAD;
}

static void scene_fracture(void)        /* C# Locrian, 138 */
{
    set.bpm = 138, set.key = 1, set.scale = 7, set.dly = 1, set.dfb = 70, set.shatter = 96;
    /*          engine  TABLE POS ATT REL RESO DECAY SUS CUT */
    trk_sound(T_LEAD, E_WT, 16, 20, 0, 20, 60, 18, 0, 100);        /* SHARD, synced, swept by its envelope, driven */
    trk_edge(T_LEAD, W_SYNC, 70, 90, 80);
    trk_seq(T_LEAD, 0, 9, 4, 96, 30);
    trk_voice(T_LEAD, 20, 0, 70);
    ST(T_LEAD, 0, 7, 0, 1);
    RAT(T_LEAD, 0, 3);
    ST(T_LEAD, 2, 8, 0, 1);
    ST(T_LEAD, 3, 10, 0, 1);
    RAT(T_LEAD, 3, 2);
    SLIDE(T_LEAD, 3);
    ST(T_LEAD, 5, 7, 0, 1);
    LATE(T_LEAD, 5, 3);
    ST(T_LEAD, 6, 13, 0, 1);
    RAT(T_LEAD, 6, 4);
    CHANCE(T_LEAD, 6, 60);
    ST(T_LEAD, 8, 9, 0, 1);
    trk_motion(T_LEAD, LS_SH, 5, 50, LT_NOTES);

    trk_sound(T_CHORD, E_WT, 64, 60, 0, 16, 30, 14, 0, 90);        /* FOLD, clusters, stabbed and burst */
    trk_edge(T_CHORD, W_FOLD, 60, 80, 90);
    trk_seq(T_CHORD, 0, 7, 4, 76, 30);
    trk_voice(T_CHORD, 0, 30, 40);
    ST(T_CHORD, 0, 0, C_CLUSTR, 1);
    RAT(T_CHORD, 0, 2);
    ST(T_CHORD, 3, 1, C_CLUSTR, 1);
    RAT(T_CHORD, 3, 4);
    LATE(T_CHORD, 3, 2);
    ST(T_CHORD, 5, 4, C_QUART, 1);
    trk_motion(T_CHORD, LS_SH, 4, 40, LT_TIMBRE);

    trk_sound(T_BASS, E_VA, 10, 90, 0, 18, 105, 22, 20, 22);       /* a saw, the resonance near screaming, driven */
    trk_edge(T_BASS, W_BEND, 0, 0, 110);
    trk_seq(T_BASS, 0, 11, 1, 112, 0);
    trk_voice(T_BASS, 30, 0, 30);
    ST(T_BASS, 0, 0, 0, 2);
    ST(T_BASS, 2, 0, 0, 1);
    RAT(T_BASS, 2, 2);
    ST(T_BASS, 3, 7, 0, 1);
    SLIDE(T_BASS, 3);
    ST(T_BASS, 4, 1, 0, 1);
    SLIDE(T_BASS, 4);
    ST(T_BASS, 6, 0, 0, 1);
    ST(T_BASS, 7, 6, 0, 1);
    RAT(T_BASS, 7, 3);
    CHANCE(T_BASS, 7, 70);
    ST(T_BASS, 9, 4, 0, 1);
    SLIDE(T_BASS, 9);
    trk_motion(T_BASS, LS_SH, 4, 30, LT_PITCH);

    trk_sound(T_ARP, E_WT, 80, 40, 0, 14, 20, 12, 0, 110);         /* DIGI, bent, its notes jumping */
    trk_edge(T_ARP, W_BEND, 80, 60, 40);
    trk_seq(T_ARP, 1, 5, 5, 64, 40);
    trk_voice(T_ARP, 0, 0, 50);
    ST(T_ARP, 0, 0, C_QUART, 2);
    ST(T_ARP, 3, 3, C_CLUSTR, 2);
    trk_motion(T_ARP, LS_SH, 3, 63, LT_NOTES);

    trk_sound(T_TEXTR, E_FM, 40, 30, 0, 12, 127, 12, 0, 120);      /* noise, crushed to grit, in fours */
    trk_seq(T_TEXTR, 0, 13, 6, 62, 20);
    trk_voice(T_TEXTR, 0, 120, 80);
    ST(T_TEXTR, 0, 12, 0, 1);
    RAT(T_TEXTR, 0, 4);
    ST(T_TEXTR, 4, 9, 0, 1);
    RAT(T_TEXTR, 4, 3);
    CHANCE(T_TEXTR, 4, 70);
    ST(T_TEXTR, 7, 13, 0, 1);
    RAT(T_TEXTR, 7, 2);
    LATE(T_TEXTR, 7, 4);
    ST(T_TEXTR, 10, 11, 0, 1);
    RAT(T_TEXTR, 10, 4);
    CHANCE(T_TEXTR, 10, 50);
    trk_motion(T_TEXTR, LS_SH, 5, 63, LT_PITCH);

    trk_sound(T_PAD, E_WT, 112, 30, 60, 80, 40, 100, 100, 40);     /* NOISE, mirrored, crushed: the air is dirty */
    trk_edge(T_PAD, W_MIRROR, 40, 0, 60);
    trk_seq(T_PAD, 3, 4, 3, 40, 50);
    trk_voice(T_PAD, 0, 50, 0);
    ST(T_PAD, 0, 0, C_CLUSTR, 2);
    ST(T_PAD, 2, 1, C_CLUSTR, 2);
    trk_motion(T_PAD, LS_DRIFT, -1, 50, LT_TIMBRE);

    trk_sound(T_GHOST, E_FM, 32, 40, 0, 20, 30, 20, 0, 80);
    trk_seq(T_GHOST, 0, 16, 5, 44, 40);
    trk_voice(T_GHOST, 0, 80, 0);
    set.sel = T_LEAD;
}

/* ------------------------------------------------------------------ the sounds --- */
/* PRESET (on any page) gives the selected track a sound: 48, six a family, scrolled family by family (SEL held: a
 * family at a time); the track takes the family's name and form. A sound is the engine, the voice, its EDGE, GLIDE
 * and CRUSH, its LFO; not the steps, level, send, rate or length. */
#define NOPRESET 255u
#define FAMSIZE 6u
typedef struct {
    const char *name;
    uint8_t engine, snd[NSND];
    uint8_t wtype, wamt, wmove, drive, glide, crush;
    uint8_t lshape;
    int8_t lrate, ldepth;
    uint8_t ltarget;
} preset_t;
/* each sound's level, by ear's stand-in: every one played on its own family's track (its register, mono or chords),
 * held and tapped, its loudness measured as hearing weighs it (ITU BS.1770's K-weighting: the lows count less, the
 * presence more), then all brought to the same (32: as it is) */
static const uint8_t PRESET_TRIM[] = {7, 33, 52, 50, 32, 9, 9, 4, 37, 34, 11, 8, 14, 35, 65, 13, 63, 62, 25, 85, 24, 36, 71, 33, 21, 54, 41, 71, 31, 35, 82, 11, 101, 56, 20, 9, 9, 79, 86, 88, 80, 47, 10, 40, 147, 16, 12, 4};
#define P_NOLFO LS_SINE, 2, 0, LT_FILTER
static const preset_t PRESET[NFAM * FAMSIZE] = {   /* a family's six, in family order (BASS .. PAD) */
    /*  name   engine  RATIO/WAVE/TABLE INDEX/ENV/POS ATT REL FB/RESO DECAY SUS CUT   EDGE: warp amt move drive
     *                                                                               GLIDE CRUSH   LFO */
    {"ROUND", E_FM, {16, 16, 4, 50, 0, 60, 70, 40}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},             /* BASS */
    {"SUBSAW", E_VA, {20, 50, 0, 20, 50, 30, 50, 36}, W_BEND, 0, 0, 0, 24, 0, P_NOLFO},
    {"DARK", E_VA, {10, 70, 0, 26, 92, 34, 30, 30}, W_BEND, 0, 0, 0, 40, 0, LS_DRIFT, -1, 30, LT_FILTER},
    {"ACID", E_VA, {80, 90, 0, 20, 110, 26, 10, 26}, W_BEND, 0, 0, 20, 40, 0, P_NOLFO},
    {"SNARL", E_VA, {10, 90, 0, 18, 105, 22, 20, 22}, W_BEND, 0, 0, 110, 30, 0, LS_SH, 4, 30, LT_PITCH},
    {"RUBBER", E_FM, {16, 48, 0, 34, 22, 52, 64, 68}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"LOW", E_FM, {8, 40, 110, 110, 60, 110, 110, 40}, W_BEND, 0, 0, 0, 0, 0, LS_DRIFT, -3, 30, LT_TIMBRE},   /* DRONE */
    {"HALF", E_FM, {8, 26, 96, 104, 12, 110, 110, 46}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"HUM", E_VA, {0, 10, 110, 110, 20, 110, 110, 30}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"GLOW", E_WT, {0, 60, 110, 110, 20, 110, 110, 86}, W_MIRROR, 30, 0, 0, 0, 0, LS_SINE, -3, 40, LT_TIMBRE},
    {"TIDE", E_VA, {30, 20, 110, 110, 60, 110, 110, 34}, W_BEND, 0, 0, 0, 0, 0, LS_SINE, -4, 50, LT_FILTER},
    {"RUST", E_WT, {64, 20, 110, 110, 30, 110, 110, 40}, W_FOLD, 40, 0, 50, 0, 40, LS_DRIFT, -3, 40, LT_TIMBRE},
    {"SHADOW", E_FM, {32, 24, 18, 62, 0, 40, 30, 66}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},           /* AIR */
    {"ECHO", E_FM, {32, 30, 0, 40, 40, 30, 0, 70}, W_BEND, 0, 0, 0, 0, 50, P_NOLFO},
    {"MIST", E_WT, {32, 50, 30, 70, 20, 60, 40, 88}, W_BEND, 0, 30, 0, 0, 0, LS_TRI, -1, 30, LT_TIMBRE},
    {"WISP", E_FM, {64, 18, 30, 80, 0, 50, 40, 80}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"BLUR", E_VA, {10, 20, 20, 60, 20, 40, 40, 50}, W_BEND, 0, 0, 0, 0, 0, LS_DRIFT, -1, 20, LT_PITCH},
    {"HOLLOW", E_FM, {32, 64, 0, 26, 30, 22, 0, 100}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"NINTHS", E_VA, {30, 40, 2, 40, 40, 40, 30, 60}, W_BEND, 0, 0, 0, 0, 0, LS_SINE, -1, 30, LT_FILTER},   /* CHORD */
    {"FOURTH", E_VA, {40, 50, 0, 30, 60, 30, 10, 44}, W_BEND, 0, 0, 0, 0, 0, LS_TRI, -2, 40, LT_FILTER},
    {"STAB", E_FM, {16, 56, 0, 30, 20, 26, 10, 80}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"POLY", E_VA, {20, 60, 0, 36, 50, 34, 20, 56}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"CHOP", E_VA, {8, 40, 0, 16, 30, 20, 0, 70}, W_BEND, 0, 0, 0, 0, 70, P_NOLFO},
    {"FOLD", E_WT, {64, 60, 0, 16, 30, 14, 0, 90}, W_FOLD, 60, 80, 90, 0, 30, LS_SH, 4, 40, LT_TIMBRE},
    {"PLUCK", E_FM, {16, 52, 0, 44, 28, 30, 8, 78}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},             /* ARP */
    {"GLASS", E_FM, {88, 60, 0, 22, 14, 20, 0, 90}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"BLIP", E_FM, {32, 40, 0, 14, 10, 12, 0, 100}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"SAWPL", E_VA, {10, 80, 0, 20, 40, 20, 0, 40}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"TINE", E_FM, {56, 30, 0, 30, 0, 24, 0, 90}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"DIGI", E_WT, {80, 40, 0, 14, 20, 12, 0, 110}, W_BEND, 80, 60, 40, 0, 0, P_NOLFO},
    {"SQ101", E_VA, {80, 64, 0, 30, 70, 40, 40, 50}, W_BEND, 0, 0, 0, 30, 0, LS_TRI, 1, 36, LT_FILTER},   /* LEAD */
    {"REED", E_FM, {16, 46, 14, 52, 62, 62, 72, 68}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"METAL", E_FM, {56, 70, 0, 30, 30, 24, 0, 96}, W_BEND, 0, 0, 0, 0, 30, LS_SH, 3, 34, LT_TIMBRE},
    {"SHARD", E_WT, {16, 20, 0, 20, 60, 18, 0, 100}, W_SYNC, 70, 90, 80, 20, 0, LS_SH, 5, 50, LT_TIMBRE},
    {"SYNC", E_WT, {48, 0, 0, 30, 40, 30, 50, 80}, W_BEND, 0, 100, 30, 0, 0, P_NOLFO},
    {"DRIFT", E_FM, {32, 30, 20, 60, 20, 60, 60, 60}, W_BEND, 0, 0, 0, 0, 0, LS_DRIFT, -1, 24, LT_PITCH},
    {"BREATH", E_FM, {24, 20, 72, 84, 122, 72, 52, 80}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},          /* TEXTR */
    {"TICK", E_FM, {40, 30, 0, 18, 127, 16, 0, 110}, W_BEND, 0, 0, 0, 0, 96, LS_SH, 5, 50, LT_PITCH},
    {"CLICK", E_FM, {72, 40, 0, 14, 110, 14, 0, 118}, W_BEND, 0, 0, 0, 0, 70, P_NOLFO},
    {"GRIT", E_FM, {40, 30, 0, 12, 127, 12, 0, 120}, W_BEND, 0, 0, 0, 0, 120, LS_SH, 5, 63, LT_PITCH},
    {"DUST", E_FM, {64, 20, 0, 10, 127, 10, 0, 127}, W_BEND, 0, 0, 0, 0, 110, LS_SH, 6, 60, LT_PITCH},
    {"HISS", E_WT, {112, 90, 40, 60, 10, 60, 60, 90}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
    {"WIDE", E_VA, {8, 30, 70, 100, 30, 100, 100, 46}, W_BEND, 0, 0, 0, 0, 0, LS_SINE, -2, 44, LT_FILTER},   /* PAD */
    {"SOFT", E_VA, {10, 10, 90, 90, 20, 90, 90, 40}, W_BEND, 0, 0, 0, 0, 0, LS_SINE, -1, 40, LT_TIMBRE},
    {"CLUSTR", E_VA, {0, 20, 100, 100, 70, 100, 100, 24}, W_BEND, 0, 0, 0, 0, 0, LS_DRIFT, -2, 50, LT_FILTER},
    {"VOX", E_WT, {32, 40, 80, 90, 30, 100, 90, 92}, W_BEND, 0, 0, 0, 0, 0, LS_TRI, -2, 50, LT_TIMBRE},
    {"DIRT", E_WT, {112, 30, 60, 80, 40, 100, 100, 40}, W_MIRROR, 40, 0, 60, 0, 50, LS_DRIFT, -1, 50, LT_TIMBRE},
    {"FMPAD", E_FM, {16, 24, 98, 104, 30, 104, 92, 58}, W_BEND, 0, 0, 0, 0, 0, P_NOLFO},
};
#define NPRESET (NFAM * FAMSIZE)

static void trk_preset(uint32_t t, uint32_t p)   /* a sound onto a track */
{
    const preset_t *P = &PRESET[p % NPRESET];
    track_t *k = &set.trk[t];
    uint32_t i;
    k->engine = P->engine;
    for (i = 0; i < NSND; i++)
        k->snd[i] = P->snd[i];
    k->wtype = P->wtype, k->wamt = P->wamt, k->wmove = P->wmove, k->drive = P->drive;
    k->glide = P->glide, k->crush = P->crush;
    k->lshape = P->lshape, k->lrate = P->lrate, k->ldepth = P->ldepth, k->ltarget = P->ltarget;
    k->preset = (uint8_t)(p % NPRESET);
    k->fam = (uint8_t)((p % NPRESET) / FAMSIZE);
    k->trim = PRESET_TRIM[p % NPRESET];
}


/* INIT: nothing written; each track a sound from its family, its register, its rate */
static void scene_splinter(void)        /* F minor, 126: lean, for PULSE to fill (no drone, no pad); a bass that moves */
{
    set.bpm = 126, set.key = 5, set.scale = 1, set.dly = 2, set.dfb = 40, set.shatter = 50;
    trk_sound(T_BASS, E_VA, 20, 85, 0, 20, 80, 26, 20, 30);        /* a rubbery saw, resonant, snapping */
    trk_seq(T_BASS, 0, 16, 1, 118, 0);
    trk_voice(T_BASS, 30, 0, 10);
    ST(T_BASS, 0, 0, 0, 2);
    ST(T_BASS, 3, 7, 0, 1);
    SLIDE(T_BASS, 3);
    ST(T_BASS, 4, 5, 0, 1);
    ST(T_BASS, 6, 3, 0, 1);
    SLIDE(T_BASS, 6);
    ST(T_BASS, 8, 0, 0, 1);
    ST(T_BASS, 10, 4, 0, 1);
    ST(T_BASS, 11, 6, 0, 1);
    SLIDE(T_BASS, 11);
    ST(T_BASS, 13, 2, 0, 1);
    ST(T_BASS, 14, 9, 0, 1);
    VEL(T_BASS, 14, 80);
    trk_motion(T_BASS, LS_DRIFT, -1, 40, LT_FILTER);

    trk_sound(T_CHORD, E_VA, 40, 70, 0, 26, 50, 22, 0, 40);         /* fourths, stabbed, falling in like comets */
    trk_seq(T_CHORD, 1, 13, 4, 70, 30);
    ST(T_CHORD, 0, 0, C_QUART, 1);
    ST(T_CHORD, 5, 3, C_QUART, 1);
    LATE(T_CHORD, 5, 2);
    ST(T_CHORD, 9, 5, C_QUART, 1);

    trk_sound(T_ARP, E_FM, 40, 70, 0, 16, 20, 10, 0, 85);           /* a tine, zapping down into place */
    trk_seq(T_ARP, 0, 7, 5, 56, 45);
    ST(T_ARP, 0, 4, 0, 1);
    CHANCE(T_ARP, 0, 80);
    ST(T_ARP, 2, 7, 0, 1);
    RAT(T_ARP, 2, 3);
    ST(T_ARP, 5, 9, 0, 1);
    CHANCE(T_ARP, 5, 60);

    trk_sound(T_TEXTR, E_FM, 40, 30, 0, 18, 127, 12, 0, 110);      /* crushed noise, sprayed everywhere */
    trk_seq(T_TEXTR, 0, 11, 6, 50, 20);
    trk_voice(T_TEXTR, 0, 96, 40);
    ST(T_TEXTR, 0, 12, 0, 1);
    ST(T_TEXTR, 2, 9, 0, 1);
    RAT(T_TEXTR, 2, 4);
    CHANCE(T_TEXTR, 2, 50);
    ST(T_TEXTR, 5, 13, 0, 1);
    ST(T_TEXTR, 7, 10, 0, 1);
    RAT(T_TEXTR, 7, 3);
    ST(T_TEXTR, 9, 11, 0, 1);
    CHANCE(T_TEXTR, 9, 60);

    trk_sound(T_LEAD, E_FM, 56, 64, 0, 40, 30, 30, 10, 90);        /* metal, rising into its notes; MOTIF works it */
    trk_seq(T_LEAD, 1, 16, 5, 66, 55);
    ST(T_LEAD, 0, 7, 0, 2);
    ST(T_LEAD, 3, 8, 0, 1);
    ST(T_LEAD, 6, 11, 0, 3);
    ST(T_LEAD, 12, 9, 0, 2);
    CHANCE(T_LEAD, 12, 70);

    trk_sound(T_GHOST, E_FM, 32, 30, 0, 40, 40, 30, 0, 70);        /* the lead's echo, far back */
    trk_seq(T_GHOST, 0, 16, 5, 40, 90);
    set.sel = T_BASS;
}

static void scene_init(void)
{
    static const uint8_t RATE[NTRACK] = {0, 4, 0, 1, 1, 0, 0, 3}, OCT[NTRACK] = {2, 2, 5, 4, 4, 5, 5, 4};
    static const uint8_t LEVEL[NTRACK] = {104, 84, 84, 84, 84, 96, 80, 84}, SEND[NTRACK] = {0, 40, 90, 50, 60, 50, 80, 70};
    uint32_t t;
    set.bpm = 110, set.key = 9, set.scale = 1, set.dly = 3;
    for (t = 0; t < NTRACK; t++) {
        trk_preset(t, t * FAMSIZE + (t == T_BASS ? 1u : 0u));   /* each its family's first (the bass: SUBSAW) */
        trk_seq(t, RATE[t], 16, OCT[t], LEVEL[t], SEND[t]);
    }
    set.sel = T_CHORD;
}

static void scene_gc(uint32_t n);
static void idm_scene(uint32_t n)
{
    uint32_t t;
    scene_clear();
    for (t = 0; t < NTRACK; t++)
        set.trk[t].preset = NOPRESET;
    if (n == 1u)
        scene_cold();
    else if (n == 2u)
        scene_broken();
    else if (n == 3u)
        scene_fracture();
    else if (n == 4u)
        scene_splinter();
    else
        scene_init();
    set.scene = (uint8_t)n;
    set.song_at = (uint8_t)n;
    scene_gc(n);
    pat_reset_all();
    for (t = 0; t < NTRACK; t++) {      /* the brush: the track's first chord's colour */
        uint32_t i;
        set.trk[t].brush = trk_poly(t) ? C_TRIAD : C_NOTE;
        for (i = 0; i < NSTEP; i++)
            if (set.trk[t].st[i].on && set.trk[t].st[i].n > 1u) {
                set.trk[t].brush = (uint8_t)step_colour(&set.trk[t].st[i], 0);
                break;
            }
    }
}

static void idm_settings_defaults(void) { idm_scene(1); }   /* (the first start: COLD playing, to hear) */

/* ------------------------------------------------------------------ the voices --- */
static volatile uint8_t playing;
static volatile uint32_t s16;           /* the next 16th to play, since PLAY */
static uint32_t smp;                     /* samples, always counting: when things are due */
#define NVOICE 16
static const float RATIO[16] = {0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 3.5f,
                                4.0f,  5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 11.0f, 13.0f};
#define HELD SV_HELD
static voice_t vox[NVOICE];
static uint32_t vox_age;
static volatile float trk_glow[NTRACK];  /* each track's last note, falling: the screens see it */
static volatile int8_t trk_last_deg[NTRACK];
static idm_lfo_t trk_lfo[NTRACK];

static float secs(uint8_t p, float lo, float hi) { return lo * fm_exp2f((float)p / 127.0f * fm_log2f(hi / lo)); }

static void voice_release(voice_t *v)
{
    if (v->on && v->stage < 2u)
        v->stage = 2;
}

static void trk_release_at(uint32_t t, uint32_t at)   /* the track's notes let go at a sample (this block's or after) */
{
    uint32_t i;
    for (i = 0; i < NVOICE; i++)
        if (vox[i].on && vox[i].trk == t && !vox[i].key && vox[i].stage < 2u
            && (vox[i].off == HELD || (int32_t)(vox[i].off - at) > 0))
            vox[i].off = at;
}

static void trk_release(uint32_t t)      /* the track's notes let go */
{
    uint32_t i;
    for (i = 0; i < NVOICE; i++)
        if (vox[i].on && vox[i].trk == t && !vox[i].key)
            voice_release(&vox[i]);
}

static uint32_t rnd_seed = 0x2F6B9A3Du;
static uint32_t rnd_u(void)
{
    rnd_seed ^= rnd_seed << 13;
    rnd_seed ^= rnd_seed >> 17;
    rnd_seed ^= rnd_seed << 5;
    return rnd_seed;
}
static float rnd_f(void) { return (float)(rnd_u() >> 8) * (1.0f / 16777216.0f); }   /* 0..1 */
static int32_t rnd_span(int32_t span) { return span > 0 ? (int32_t)(rnd_u() % (uint32_t)(2 * span + 1)) - span : 0; }

/* ---- GEN (as PULSE's): a Turing machine for each track. Its register (LENGTH bits) turns a bit at each step; the
 * bit coming round is flipped by chance: never at LOCK 127 (a loop), half the time at 0 (new each time), now and then
 * between (it slips). Its value (0..255) drives what GEN is set to: STEPS (which steps play, written or not: RANGE
 * how many), ORDER (which step plays here: RANGE how far it reaches), NOTES (degrees up or down the scale: RANGE how
 * wide, to an octave each way), VEL (quieter: RANGE how much). The steps as written are kept: GEN off, as before.
 * CHANCE's settings (a HOME page: a key rolls new sounds, notes or steps) are kept with it, an object of their own.
 * DRIFT: each bar, now and then, one of a playing track's sound values wanders a little (not saved: a SAVE keeps
 * the sound as set). ---- */
enum { GK_TAILS, GK_BASS, GK_ONE, NGK };   /* BREAKS KEEP: in a gap, only the echoes; the bass; one track */
static const char *const GK_NAME[NGK] = {"TAILS", "BASS", "ONE"};
enum { AS_OFF, AS_BUILD, AS_ARC, AS_WAVES, AS_DRIFT, NAS };   /* ARRANGE's curves */
static const char *const AS_NAME[NAS] = {"OFF", "BUILD", "ARC", "WAVES", "DRIFT"};
enum { GD_OFF, GD_STEPS, GD_ORDER, GD_NOTES, GD_VEL, GD_MOTIF, GD_CELLS, NGD };
static const char *const GD_NAME[NGD] = {"OFF", "STEPS", "ORDER", "NOTES", "VEL", "MOTIF", "CELLS"};
enum { CW_SOUND, CW_NOTES, CW_STEPS, CW_ALL, NCW };
static const char *const CW_NAME[NCW] = {"SOUND", "NOTES", "STEPS", "ALL"};
enum { CO_TRACK, CO_GROUP, CO_ALL, NCO };   /* CHANCE WHO: the track, its four (T1-T4 or T5-T8, as the mixer), all */
static const char *const CO_NAME[NCO] = {"TRACK", "GROUP", "ALL"};
typedef struct {
    uint8_t dest, lock, len, range;
} gen_t;
typedef struct {
    uint32_t magic;
    gen_t g[NTRACK];
    uint8_t depth, what, who, drift;     /* CHANCE: how far a roll goes; what (CW_*); who (CO_*); DRIFT */
    uint8_t a_shape, a_len, a_harm, a_pats;   /* ARRANGE: its curve (AS_*; 0 off), its bars (8 << a_len), how much
                                          * the chords move, how often the pattern changes */
    int8_t p_amt[NTRACK];                /* NOTE: each note's pitch swoop, semitones (-48..48: from above, below) */
    uint8_t p_time[NTRACK], spray[NTRACK], width[NTRACK];   /* how long it takes; SPRAY; WIDTH */
    uint8_t gaps, gap_len, gap_keep, freeze;   /* BREAKS: how often a bar ends in a gap; its longest (2 << gap_len
                                          * 16ths); what stays (GK_*); FREEZE: how often SHATTER holds a grain */
} gc_t;
#define GC_MAGIC 0x47434303u
static gc_t gc;
static uint32_t gc_saved;
static uint16_t gen_reg[NTRACK];
static uint8_t gen_v[NTRACK][NSTEP];     /* GEN's value at each step, as it last passed */
static volatile uint16_t gen_play[NTRACK];   /* GEN on STEPS: the steps it played, last time round */
static volatile int8_t gen_doff[NTRACK]; /* GEN on NOTES: this step's degrees */
static volatile int16_t gen_inv[NTRACK]; /* MOTIF: this step upside down about it (NOINV: not) */
static volatile float gen_vel[NTRACK];   /* GEN on VEL: this step's */
static int8_t drift_off[NTRACK][NSND];   /* DRIFT: where each sound value has wandered */

static void gc_note_defaults(void)      /* NOTE, BREAKS as at the start (a scene sets its own) */
{
    uint32_t t;
    for (t = 0; t < NTRACK; t++)
        gc.p_amt[t] = 0, gc.p_time[t] = 40, gc.spray[t] = 0, gc.width[t] = 0;
    gc.gaps = 0, gc.gap_len = 2, gc.gap_keep = GK_TAILS, gc.freeze = 0;
}
static void gc_defaults(void)
{
    uint32_t t;
    memset(&gc, 0, sizeof gc);
    gc.magic = GC_MAGIC;
    for (t = 0; t < NTRACK; t++)
        gc.g[t].lock = 100, gc.g[t].len = 8, gc.g[t].range = 64;
    gc.depth = 48, gc.what = CW_NOTES, gc.who = CO_TRACK;
    gc.a_len = 1;
    gc_note_defaults();
}
static void scene_gc(uint32_t n)        /* a scene's NOTE, BREAKS, GEN (and ARRANGE off): loading replaces it all */
{
    uint32_t t;
    gc_note_defaults();
    for (t = 0; t < NTRACK; t++)
        gc.g[t].dest = GD_OFF;
    gc.a_shape = AS_OFF;
    if (n != 4u)
        return;
    gc.p_amt[T_BASS] = -3, gc.p_time[T_BASS] = 12, gc.spray[T_BASS] = 35;   /* SPLINTER: the bass scooping up */
    gc.g[T_BASS].dest = GD_MOTIF, gc.g[T_BASS].lock = 70, gc.g[T_BASS].len = 4, gc.g[T_BASS].range = 55;
    gc.p_amt[T_CHORD] = 12, gc.p_time[T_CHORD] = 45, gc.spray[T_CHORD] = 70, gc.width[T_CHORD] = 90;
    gc.p_amt[T_ARP] = 19, gc.p_time[T_ARP] = 6, gc.spray[T_ARP] = 100, gc.width[T_ARP] = 120;
    gc.p_amt[T_TEXTR] = -7, gc.p_time[T_TEXTR] = 10, gc.spray[T_TEXTR] = 120, gc.width[T_TEXTR] = 127;
    gc.p_amt[T_LEAD] = -12, gc.p_time[T_LEAD] = 30, gc.spray[T_LEAD] = 40, gc.width[T_LEAD] = 30;
    gc.g[T_LEAD].dest = GD_MOTIF, gc.g[T_LEAD].lock = 40, gc.g[T_LEAD].len = 4, gc.g[T_LEAD].range = 80;
    gc.gaps = 55, gc.gap_len = 2, gc.gap_keep = GK_BASS, gc.freeze = 50;
}
static int gc_ok(void)
{
    uint32_t t;
    if (gc.magic != GC_MAGIC || gc.depth > 127u || gc.what >= NCW || gc.who >= NCO || gc.drift > 127u
        || gc.a_shape >= NAS || gc.a_len > 3u || gc.a_harm > 127u || gc.a_pats > 127u || gc.gaps > 127u
        || gc.gap_len > 3u || gc.gap_keep >= NGK || gc.freeze > 127u)
        return 0;
    for (t = 0; t < NTRACK; t++)
        if (gc.p_amt[t] < -48 || gc.p_amt[t] > 48 || gc.p_time[t] > 127u || gc.spray[t] > 127u || gc.width[t] > 127u)
            return 0;
    for (t = 0; t < NTRACK; t++)
        if (gc.g[t].dest >= NGD || gc.g[t].lock > 127u || gc.g[t].len < 2u || gc.g[t].len > 16u || gc.g[t].range > 127u)
            return 0;
    return 1;
}
static uint32_t gen_tick(uint32_t t, uint32_t k)   /* audio interrupt: the register on a step; its value */
{
    const gen_t *g = &gc.g[t];
    uint32_t len = g->len, mask = (1u << len) - 1u, r = gen_reg[t] & mask, v;
    r = ((r << 1) | (r >> (len - 1u) & 1u)) & mask;
    if ((rnd_u() & 0xFFFFu) < (uint32_t)(127 - g->lock) * 258u)   /* (0 .. half the time) */
        r ^= 1u;
    if (!r)                              /* (never all zeros: it would stay there) */
        r = 1u << (rnd_u() % len);
    gen_reg[t] = (uint16_t)((gen_reg[t] & ~mask) | r);
    v = r * 255u / mask;
    gen_v[t][k % NSTEP] = (uint8_t)v;
    return v;
}
static int32_t gen_notes(int32_t rng, uint32_t v)   /* GEN on NOTES: degrees, RANGE wide (127: an octave each way) */
{
    int32_t n = rng * 14 / 127;
    return (int32_t)v * (n + 1) / 256 - n / 2;
}
static uint32_t gen_order(int32_t rng, uint32_t base, uint32_t v, uint32_t n)   /* GEN on ORDER: the step played */
{
    int32_t off = ((int32_t)v - 128) * rng * (int32_t)n / (127 * 256);
    return (uint32_t)(((int32_t)base + off) % (int32_t)n + (int32_t)n) % n;
}

/* ---- GEN MOTIF: the track's phrase, as written, developed as a composer would. Each time round, by chance (LOCK
 * 127: never; 0: every time), a new variation: moved up or down the scale, turned upside down (around its first
 * note), played backwards, shifted along, its first half alone, passing notes between its leaps; RANGE how far
 * (low: a step up or down; high: several at once). Every LENGTH times round, the theme again, as written ---- */
typedef struct {
    uint8_t cyc, rev, inv, frag, orn, rot;
    int8_t tr;
} motif_t;
static motif_t mo[NTRACK];
static void motif_next(uint32_t t)       /* audio interrupt: the track's phrase coming round again */
{
    const gen_t *g = &gc.g[t];
    motif_t *m = &mo[t];
    uint32_t len = set.trk[t].len, cyc = (uint32_t)m->cyc + 1u;
    float r = (float)g->range / 127.0f;
    if (cyc % g->len == 0u) {            /* home: the theme */
        memset(m, 0, sizeof *m);
        m->cyc = (uint8_t)cyc;
        return;
    }
    m->cyc = (uint8_t)cyc;
    if (rnd_f() * 127.0f >= (float)(127u - g->lock))
        return;                          /* (this time round, as it was) */
    memset(m, 0, sizeof *m);
    m->cyc = (uint8_t)cyc;
    if (rnd_f() < 0.35f + r * 0.4f)
        m->tr = (int8_t)rnd_span(1 + (int32_t)(r * 4.0f));
    if (len > 3u && rnd_f() < r * 0.6f)
        m->rot = (uint8_t)(2u * (1u + rnd_u() % (len / 2u - 1u)) % len);   /* (by 2s: the groove kept) */
    if (r > 0.3f && rnd_f() < r * 0.5f)
        m->rev = 1;
    if (r > 0.3f && rnd_f() < r * 0.5f)
        m->inv = 1;
    if (r > 0.6f && len > 3u && rnd_f() < r * 0.4f)
        m->frag = 1;
    if (r > 0.45f && rnd_f() < r * 0.5f)
        m->orn = 1;
    if (!m->tr && !m->rot && !m->rev && !m->inv && !m->frag && !m->orn)
        m->tr = (int8_t)(rnd_u() & 1u ? 1 : -1);   /* (something, always) */
}

/* ---- GEN CELLS: every track on CELLS one row of a grid, its sixteen steps across, the rows in track order; each
 * bar, every cell lives or dies by its eight neighbours (the steps beside it, on its track and the tracks next to it
 * on CELLS) and the RULE (RANGE): the tracks answer each other. A cell alive plays its step; one born where nothing's
 * written takes the nearest written note. LOCK: how seldom a cell flips by chance; LENGTH: the bars before it starts
 * again from the steps as written (and an empty row: at once) ---- */
typedef struct {
    uint16_t born, live;
    const char *name;
} cell_rule_t;
#define CB(n) (1u << (n))
static const cell_rule_t CELL_RULE[] = {
    {CB(3), CB(2) | CB(3), "LIFE"},
    {CB(3) | CB(6), CB(2) | CB(3), "HIGHLIFE"},
    {CB(2), 0, "SEEDS"},
    {CB(3), CB(1) | CB(2) | CB(3) | CB(4) | CB(5), "MAZE"},
    {CB(3) | CB(6) | CB(7) | CB(8), CB(3) | CB(4) | CB(6) | CB(7) | CB(8), "DAY+NIGHT"},
    {CB(1), CB(1), "GNARL"},
    {CB(3) | CB(5) | CB(7), CB(1) | CB(3) | CB(5) | CB(8), "AMOEBA"},
};
#define NCELL_RULE (sizeof CELL_RULE / sizeof CELL_RULE[0])
static volatile uint16_t cells[NTRACK];  /* each CELLS row: the steps alive */
static volatile uint8_t cell_gen[NTRACK];
static const cell_rule_t *cell_rule(uint32_t t) { return &CELL_RULE[gc.g[t].range * NCELL_RULE / 128u]; }
static void cells_seed(uint32_t t)       /* the row, from the steps as written */
{
    const track_t *k = &set.trk[t];
    uint32_t i, m = 0;
    for (i = 0; i < k->len; i++)
        m |= (uint32_t)k->st[i].on << i;
    if (!m)                              /* (nothing written: a few to start from) */
        m = 0x1111u & ((1u << k->len) - 1u);
    cells[t] = (uint16_t)(m ? m : 1u);
    cell_gen[t] = 0;
}
static void cells_step(void)             /* audio interrupt, a bar: a generation */
{
    uint32_t rows[NTRACK], nr = 0, r, i, t;
    uint16_t nx[NTRACK];
    for (t = 0; t < NTRACK; t++)
        if (gc.g[t].dest == GD_CELLS) {
            if (!cells[t])
                cells_seed(t);
            rows[nr++] = t;
        }
    for (r = 0; r < nr; r++) {
        const cell_rule_t *ru = cell_rule(rows[r]);
        uint32_t len = set.trk[rows[r]].len, m = 0;
        for (i = 0; i < len; i++) {
            uint32_t n = 0, q, alive = cells[rows[r]] >> i & 1u;
            int32_t dr, dc;
            for (dr = -1; dr <= 1; dr++) {
                int32_t rr = (int32_t)r + dr;
                if (rr < 0 || rr >= (int32_t)nr)
                    continue;
                for (dc = -1; dc <= 1; dc++) {
                    if (!dr && !dc)
                        continue;
                    q = ((uint32_t)((int32_t)i + dc + (int32_t)len)) % len;
                    n += cells[rows[rr]] >> q & 1u;
                }
            }
            if (alive ? ru->live >> n & 1u : ru->born >> n & 1u)
                m |= 1u << i;
        }
        nx[r] = (uint16_t)m;
    }
    for (r = 0; r < nr; r++) {
        const gen_t *g = &gc.g[rows[r]];
        uint32_t len = set.trk[rows[r]].len;
        t = rows[r];
        cells[t] = nx[r];
        if (rnd_f() * 127.0f < (float)(127u - g->lock) * 0.5f)   /* LOCK: a cell flipped by chance */
            cells[t] ^= (uint16_t)(1u << (rnd_u() % len));
        if (++cell_gen[t] >= g->len || !cells[t])   /* LENGTH: from the steps again (and empty: at once) */
            cells_seed(t);
    }
}

/* MOTIF, CELLS: the step that plays at pos (src), its degrees moved (doff), its loudness (vm); 0: none */
static int gen_map(uint32_t t, uint32_t pos, uint32_t *src, int32_t *doff, int32_t *inv, float *vm)
{
    const track_t *k = &set.trk[t];
    uint32_t len = k->len, i;
    *doff = 0;
    *inv = NOINV;
    *vm = 1.0f;
    if (gc.g[t].dest == GD_CELLS) {
        if (!cells[t])
            cells_seed(t);
        if (!(cells[t] >> pos & 1u))
            return 0;
        *src = pos;
        if (!k->st[pos].on) {            /* born: the nearest written note */
            *vm = 0.85f;
            for (i = 1; i <= len / 2u; i++) {
                if (k->st[(pos + i) % len].on) {
                    *src = (pos + i) % len;
                    break;
                }
                if (k->st[(pos + len - i) % len].on) {
                    *src = (pos + len - i) % len;
                    break;
                }
            }
        }
        return 1;
    } else {
        const motif_t *m = &mo[t];
        uint32_t half = (len + 1u) / 2u, sp = pos, span = m->frag ? half : len;
        int32_t a, b;
        for (i = 0; i < len && m->inv; i++)   /* (the theme's first note: inversions turn on it) */
            if (k->st[i].on) {
                *inv = k->st[i].note[0];
                break;
            }
        if (m->frag)
            sp %= half;
        if (m->rev)
            sp = span - 1u - sp;
        sp = (sp + m->rot) % len;
        if (k->st[sp].on) {
            *src = sp;
            *doff = m->tr;
            return 1;
        }
        if (m->orn) {                    /* a passing note, between a leap's two (their lowest) */
            const step_t *p = &k->st[(sp + len - 1u) % len], *n = &k->st[(sp + 1u) % len];
            if (p->on && n->on) {
                a = semi_deg(p->note[0], 0);
                b = semi_deg(n->note[0], 0);
                if (b - a >= 2 || a - b >= 2) {
                    *src = (sp + len - 1u) % len;
                    *doff = (a + b) / 2 - a + m->tr;
                    *vm = 0.6f;
                    return 1;
                }
            }
        }
        return 0;
    }
}

/* a note on: at (the sample it starts: this block or after), len (samples to its release; HELD: a key holds it) */
static voice_t *voice_on(uint32_t t, int32_t note, float vel, uint32_t at, uint32_t len, uint32_t key, float cents)
{
    const track_t *k = &set.trk[t];
    uint8_t D[NSND];                     /* (its sound, DRIFT's wander added) */
    const uint8_t *P = D;
    uint32_t i, pick = 0;
    voice_t *v;
    float sp = 0.0f, r1 = 0.0f, r2 = 0.0f, r3 = 0.0f;
    for (i = 0; i < NSND; i++)
        D[i] = (uint8_t)clamp((int32_t)k->snd[i] + drift_off[t][i], 0, 127);
    float pan, quiet = 1e9f;
    for (i = 0; i < NVOICE; i++) {       /* a free one; else the quietest letting go; else the quietest */
        float score;
        if (!vox[i].on) {
            pick = i;
            break;
        }
        score = vox[i].amp * vox[i].gain + (vox[i].stage == 2u ? 0.0f : 10.0f) + (vox[i].key ? 20.0f : 0.0f);
        if (score < quiet) {
            quiet = score;
            pick = i;
        }
    }
    v = &vox[pick];
    v->dc = v->on ? v->last : 0.0f;      /* (taken while sounding: where it was fades out, not jumps) */
    v->on = 0;
    v->engine = k->engine;
    v->p1 = v->p2 = v->prev = 0.0f;
    v->y1 = v->y2 = v->y3 = v->y4 = 0.0f;
    v->hpx = v->hpy = 0.0f;
    v->ic1 = v->ic2 = 0.0f;
    if (k->engine != E_FM) {             /* VA, WT: drift, the analog's slop, a few cents each note */
        cents += (rnd_f() - 0.5f) * 8.0f;
        v->p1 = rnd_f();
        v->p2 = rnd_f();
    }
    v->f = v->ft = dsp_note_f((float)note + cents * 0.01f) / SR;
    v->kg = 1.0f;
    if (gc.p_amt[t]) {                   /* NOTE PITCH: from above or below, gliding home (the comet, the zap) */
        v->f = fm_minf(v->ft * fm_exp2f((float)gc.p_amt[t] / 12.0f), 0.4f);
        v->kg = 1.0f - dsp_fall(secs(gc.p_time[t], 0.004f, 1.5f) * 0.4f);
    }
    if (gc.spray[t]) {                   /* SPRAY: this note's own (its colour, its length) */
        sp = (float)gc.spray[t] / 127.0f;
        r1 = rnd_f() - 0.5f, r2 = rnd_f() - 0.5f, r3 = rnd_f() - 0.5f;
    }
    v->ratio = RATIO[P[SN_RATIO] >> 3];
    v->index = (float)P[SN_INDEX] * (float)P[SN_INDEX] / (127.0f * 127.0f) * 5.0f * (0.6f + 0.4f * vel);
    v->ienv = 1.0f;
    v->ki = dsp_fall(secs(P[SN_DECAY], 0.03f, 5.0f) * 0.6f * fm_exp2f(r3 * sp * 3.0f));
    v->index *= fm_exp2f(r2 * sp * 2.0f);
    v->fb = (float)P[SN_FEEDBK] * (float)P[SN_FEEDBK] / (127.0f * 127.0f) * 1.8f;   /* (past ~1: noise) */
    /* VA: WAVE 0..63 saw to saw+square, 64..127 the pulse narrowing; ENVMOD the filter envelope's reach; RESO; the
     * CUTOFF (the key follows half) */
    v->wave = (float)P[SN_RATIO] / 127.0f;
    v->envamt = (float)P[SN_INDEX] / 127.0f * 7.0f * (0.5f + 0.5f * vel);
    v->res = (float)P[SN_FEEDBK] / 127.0f * 0.98f;
    v->cut = 30.0f * fm_exp2f((float)P[SN_FILTER] / 127.0f * 9.0f) * fm_exp2f(((float)note - 60.0f) / 24.0f);
    v->det = trk_poly(t) ? 1.0f + (ROLE_DETUNE[k->fam] + 5.0f) * 0.000578f : 0.5f;   /* poly: a detuned pair; mono: a sub */
    v->table = (uint8_t)(P[SN_RATIO] >> 4);
    v->wpos = (float)P[SN_INDEX] / 127.0f;
    v->wmove = (float)k->wmove / 127.0f * (0.5f + 0.5f * vel);
    v->wamt = (float)k->wamt / 127.0f;
    v->wtype = k->wtype;
    v->drive = (float)k->drive * (float)k->drive / (127.0f * 127.0f) * 14.0f;
    v->cut *= fm_exp2f(r1 * sp * 4.0f);   /* (SPRAY: its brightness, its envelope, where in the table) */
    v->envamt *= fm_maxf(0.0f, 1.0f + r2 * sp * 1.6f);
    v->wpos = fm_clampf(v->wpos + r3 * sp, 0.0f, 1.0f);
    if (k->engine == E_WT)               /* (the wavetable's filter: no envelope of its own; MOVE sweeps the table) */
        v->envamt = 0.0f;
    v->amp = 0.0f;
    v->stage = 0;
    v->ka = 1.0f - dsp_fall(secs(P[SN_ATTACK], 0.0008f, 3.0f) * 0.4f);
    v->kd = dsp_fall(secs(P[SN_DECAY], 0.03f, 6.0f) * 0.3f * fm_exp2f(r3 * sp * 3.0f));
    v->kr = dsp_fall(secs(P[SN_RELEASE], 0.01f, 6.0f) * 0.3f);
    v->sus = (float)P[SN_SUSTAIN] / 127.0f;
    if (k->engine == E_FM) {
        float cut = fm_minf(70.0f * fm_exp2f((float)P[SN_FILTER] / 127.0f * 7.9f + r1 * sp * 3.0f) * (0.8f + 0.4f * vel), 16000.0f);
        svf_c_t fc = svf_coef(svf_g(cut), 1.1f);
        v->fa1 = fc.a1, v->fa2 = fc.a2, v->fa3 = fc.a3;
    }
    v->hold = (uint8_t)(1u + k->crush / 9u);                /* CRUSH: held 1..15 samples, then fewer bits */
    v->qbits = (uint8_t)(k->crush > 64u ? 12u - (k->crush - 64u) / 8u : 0u);
    v->holdc = 0;
    v->held = 0.0f;
    v->gain = vel * (float)k->level / 127.0f * 0.15f * (float)k->trim * (1.0f / 32.0f) * ROLE_GAIN[k->fam] * (k->engine == E_VA ? 0.8f : 1.0f);
    pan = fm_clampf(ROLE_PAN[t] + cents * 0.02f + (gc.width[t] ? (rnd_f() - 0.5f) * 2.0f * (float)gc.width[t] / 127.0f : 0.0f),
                    -1.0f, 1.0f);           /* (WIDTH: each note somewhere else) */
    v->pl = 1.0f - (pan > 0.0f ? pan : 0.0f) * 0.7f;
    v->pr = 1.0f + (pan < 0.0f ? pan : 0.0f) * 0.7f;
    v->trk = (uint8_t)t;
    v->off = len == HELD ? HELD : at + len;
    v->start = (uint16_t)((int32_t)(at - smp) > 0 ? at - smp : 0u);
    v->key = (uint8_t)key;
    v->age = ++vox_age;
    v->on = 1;
    trk_glow[t] = 1.0f;
    return v;
}

static float snd_l[APP_BLOCK], snd_r[APP_BLOCK];   /* the dry mix being built; the sends go to fx_snd_* */
static float shb_l[APP_BLOCK], shb_r[APP_BLOCK];   /* the tracks SHATTER takes, apart */
static float trk_pitch[NTRACK], trk_cutmul[NTRACK], trk_timbre[NTRACK];   /* each track's LFO, this block */

/* The wavetables: eight of SCAPE's own, each eight frames to morph across, each frame a cycle of 256 drawn in the time
 * domain (a process: a formant sweep, random spikes, vowels, a synced saw, a fold, steps, FM, noisy spectra), then
 * band-limited by its own harmonics: 48 (to ~460 Hz) and 12 (above), so the high notes don't fold back as much. Made
 * at boot (a fraction of a second), kept in the pool. */
static int16_t wt_tab[NTABLE][WT_FRAMES][2][WT_N] PLAT_POOL;
static uint32_t wt_hash(uint32_t a) { a ^= a >> 16; a *= 0x7FEB352Du; a ^= a >> 15; a *= 0x846CA68Bu; return a ^ a >> 16; }
static float wt_rnd(uint32_t a) { return (float)(wt_hash(a) >> 8) * (1.0f / 16777216.0f); }

static float wt_raw(uint32_t tb, float x, float p)   /* the table's frame at morph x (0..1), at phase p (0..1) */
{
    float y = 0.0f;
    uint32_t k;
    switch (tb) {
    case 0: {                            /* GLASS: a formant climbing the harmonics */
        float c = 1.0f + x * 18.0f;
        for (k = 1; k <= 28u; k++) {
            float d = ((float)k - c) / 2.5f;
            y += fm_exp2f(-d * d * 1.44f) * dsp_sin((float)k * p);
        }
        return y;
    }
    case 1:                              /* SHARD: random spikes, the high ones rising as it morphs */
        for (k = 1; k <= 40u; k++) {
            float r = wt_rnd(k * 7919u + 1u), a = r * r * r * r;
            a *= fm_exp2f(-(float)k * (1.0f - x) * 0.12f) * (0.3f + x * (float)(k > 8u) * 1.5f);
            y += a * dsp_sin((float)k * p + wt_rnd(k * 104729u));
        }
        return y;
    case 2: {                            /* VOX: two formants through the vowels */
        static const float F1[5] = {800, 400, 300, 450, 330}, F2[5] = {1150, 1900, 2300, 800, 1000};
        float vx = x * 3.999f, fr = vx - fm_floorf(vx);
        uint32_t i = (uint32_t)vx;
        float f1 = (F1[i] + (F1[i + 1] - F1[i]) * fr) / 110.0f, f2 = (F2[i] + (F2[i + 1] - F2[i]) * fr) / 110.0f;
        for (k = 1; k <= 30u; k++) {
            float d1 = ((float)k - f1) / 1.4f, d2 = ((float)k - f2) / 2.0f;
            y += (fm_exp2f(-d1 * d1 * 1.44f) + 0.6f * fm_exp2f(-d2 * d2 * 1.44f)) * dsp_sin((float)k * p);
        }
        return y;
    }
    case 3: {                            /* SYNC: a saw, its slave cycling faster */
        float q = p * (1.0f + x * 7.0f);
        return (2.0f * (q - fm_floorf(q)) - 1.0f) * (1.0f - p * 0.3f);
    }
    case 4:                              /* FOLD: a sine folded over and over */
        return dsp_sin(dsp_sin(p) * (0.25f + x * 2.4f));
    case 5: {                            /* DIGI: a sine in fewer and fewer steps, a pulse creeping in */
        float lv = 9.0f - x * 7.0f, sn = dsp_sin(p);
        y = fm_floorf(sn * lv + 0.5f) / lv;
        return y * (1.0f - x * 0.5f) + (p < 0.5f - x * 0.4f ? 0.5f : -0.5f) * x;
    }
    case 6:                              /* FMX: three-to-one, the index climbing */
        return dsp_sin(p + x * 1.1f * dsp_sin(p * 3.0f) + x * 0.4f * dsp_sin(p * 7.0f));
    default:                             /* NOISE: random phases, dark to bright */
        for (k = 1; k <= 48u; k++) {
            float a = (0.3f + wt_rnd(k * 31u + 7u)) * fm_exp2f(-(float)k * (0.25f - x * 0.24f));
            y += a * dsp_sin((float)k * p + wt_rnd(k * 131u + 3u));
        }
        return y;
    }
}

static void wt_init(void)
{
    static float raw[WT_N], cs[WT_N], sn[WT_N], re[49], im[49];
    uint32_t tb, fr, i, h, lv;
    for (i = 0; i < WT_N; i++) {
        sn[i] = dsp_sin((float)i / (float)WT_N);
        cs[i] = dsp_sin((float)i / (float)WT_N + 0.25f);
    }
    for (tb = 0; tb < NTABLE; tb++)
        for (fr = 0; fr < WT_FRAMES; fr++) {
            for (i = 0; i < WT_N; i++)
                raw[i] = wt_raw(tb, (float)fr / (float)(WT_FRAMES - 1u), (float)i / (float)WT_N);
            for (h = 1; h <= 48u; h++) {     /* its harmonics */
                float a = 0.0f, b = 0.0f;
                for (i = 0; i < WT_N; i++) {
                    uint32_t j = (h * i) & (WT_N - 1u);
                    a += raw[i] * cs[j];
                    b += raw[i] * sn[j];
                }
                re[h] = a, im[h] = b;
            }
            for (lv = 0; lv < 2u; lv++) {    /* back, with 48 or 12 of them, at a full peak */
                uint32_t nh = lv ? 12u : 48u;
                float pk = 1e-6f;
                for (i = 0; i < WT_N; i++) {
                    float y = 0.0f;
                    for (h = 1; h <= nh; h++) {
                        uint32_t j = (h * i) & (WT_N - 1u);
                        y += re[h] * cs[j] + im[h] * sn[j];
                    }
                    raw[i] = y;
                    if (fm_fabsf(y) > pk)
                        pk = fm_fabsf(y);
                }
                for (i = 0; i < WT_N; i++)
                    wt_tab[tb][fr][lv][i] = (int16_t)(raw[i] / pk * 30000.0f);
            }
        }
}

static float wt_read(const voice_t *v, float ph, float fpos, uint32_t lv)   /* the table at a phase, between frames */
{
    uint32_t f0 = (uint32_t)fpos, f1 = f0 + 1u < WT_FRAMES ? f0 + 1u : f0, i0, i1;
    float ff = fpos - (float)f0, x = ph * (float)WT_N, fx;
    const int16_t *a = wt_tab[v->table][f0][lv], *b = wt_tab[v->table][f1][lv];
    i0 = (uint32_t)x & (WT_N - 1u);
    i1 = (i0 + 1u) & (WT_N - 1u);
    fx = x - fm_floorf(x);
    {
        float ya = (float)a[i0] + ((float)a[i1] - (float)a[i0]) * fx;
        float yb = (float)b[i0] + ((float)b[i1] - (float)b[i0]) * fx;
        return (ya + (yb - ya) * ff) * (1.0f / 30000.0f);
    }
}

static float wt_warp(uint32_t type, float a, float p)   /* WARP on the phase */
{
    switch (type) {
    case W_BEND: {                       /* the cycle bent towards its end */
        float k = 1.0f + a * 6.0f;
        return p * k / (1.0f + (k - 1.0f) * p);
    }
    case W_SYNC: {
        float q = p * (1.0f + a * 6.0f);
        return q - fm_floorf(q);
    }
    case W_MIRROR: {
        float m = p < 0.5f ? 2.0f * p : 2.0f - 2.0f * p;
        return p + (m - p) * a;
    }
    default:
        return p;
    }
}


/* the CPU page (HOME 5): each block's time, by who spent it, in % of the block's budget (5.8 ms); averaged and the
 * worst lately; the blocks that ran over; the voices; the samples the output had to clip */
#define CPU_BUDGET ((float)APP_BLOCK / 44100.0f * 1e6f * (float)PLAT_TICKS_PER_US)
static uint32_t cpu_t[NTRACK], cpu_t2[NTRACK], cpu_fx, cpu_sh;
static float cpu_avg_t[NTRACK], cpu_avg_fx, cpu_avg_sh, cpu_avg, cpu_peak, cpu_peak_t[NTRACK];
static uint32_t cpu_peak_at, cpu_over, cpu_clip, cpu_blocks, cpu_shed;
static uint8_t cpu_vox, cpu_vox_peak;

/* the voices, a block: each voice's ctx worked out here, then the voices split between the two cores by what they
 * cost (FM 1, VA 2, WT 3), each core into its own buffers; the second core's added in after */
static float c2_snd[2][APP_BLOCK], c2_shb[2][APP_BLOCK], c2_fd[APP_BLOCK], c2_fr[APP_BLOCK];
static float sv_tmp[2][APP_BLOCK];
static sv_ctx_t sv_ctx[NVOICE];
static uint8_t c2_list[NVOICE], c2_n;
static uint32_t c2_ticks[NTRACK];
static uint8_t two_cores;

static void c2_job(uint32_t arg)         /* the second core: its share of the voices */
{
    uint32_t j;
    (void)arg;
    for (j = 0; j < c2_n; j++) {
        voice_t *v = &vox[c2_list[j]];
        uint32_t t0 = plat_ticks24();
        PLAT_FAR(sv_render)(v, &sv_ctx[c2_list[j]]);
        c2_ticks[v->trk] += plat_ticks24() - t0;
    }
}

static void voices_render(uint32_t n)    /* audio interrupt: every voice, the whole block */
{
    static const uint8_t COST[NENGINE] = {1, 2, 3};
    uint32_t i, j, load[2] = {0, 0}, on2;
    uint8_t mine[NVOICE], nm = 0;
    c2_n = 0;
    for (i = 0; i < n; i++)
        c2_snd[0][i] = c2_snd[1][i] = c2_shb[0][i] = c2_shb[1][i] = c2_fd[i] = c2_fr[i] = 0.0f;
    for (j = 0; j < NVOICE; j++) {
        voice_t *v = &vox[j];
        sv_ctx_t *c = &sv_ctx[j];
        uint32_t t, core;
        float send;
        int32_t d;
        if (!v->on)
            continue;
        t = v->trk;
        core = two_cores && load[1] < load[0] ? 1u : 0u;
        load[core] += COST[v->engine];
        send = (float)set.trk[t].send / 127.0f;
        c->sd = send * 0.45f;
        c->sr = send * 0.6f;
        if (send > 0.0f)
            fx_sent = 1;
        c->pm = trk_pitch[t];
        c->timbre = trk_timbre[t];
        c->n = n;
        d = v->off == HELD || v->stage == 2u ? (int32_t)n : (int32_t)(v->off - smp);
        c->rel = (uint32_t)(d < 0 ? 0 : d > (int32_t)n ? (int32_t)n : d);
        c->wt = &wt_tab[v->table][0][0][0];
        c->tmp = sv_tmp[core];
        if (v->engine != E_FM) {         /* the cutoff, a block's worth at once (the envelope moves slowly enough) */
            float fc = v->cut * fm_exp2f(v->ienv * v->envamt) * trk_cutmul[t];
            if (fc > 16000.0f)
                fc = 16000.0f;
            c->gcut = 1.0f - fm_exp2f(-6.2832f * fc / SR * 1.4427f);
        }
        if (core) {
            c->ol = set.trk[t].shin ? c2_shb[0] : c2_snd[0];
            c->or_ = set.trk[t].shin ? c2_shb[1] : c2_snd[1];
            c->fd = c2_fd;
            c->fr = c2_fr;
            c2_list[c2_n++] = (uint8_t)j;
        } else {
            c->ol = set.trk[t].shin ? shb_l : snd_l;
            c->or_ = set.trk[t].shin ? shb_r : snd_r;
            c->fd = fx_snd_d;
            c->fr = fx_snd_r;
            mine[nm++] = (uint8_t)j;
        }
    }
    for (j = 0; j < NTRACK; j++)
        c2_ticks[j] = 0;
    on2 = c2_n && plat_cpu2_on() && plat_cpu2_run(c2_job, 0);
    for (j = 0; j < nm; j++) {
        voice_t *v = &vox[mine[j]];
        uint32_t t0 = plat_ticks24();
        PLAT_FAR(sv_render)(v, &sv_ctx[mine[j]]);
        cpu_t[v->trk] += plat_ticks24() - t0;
    }
    if (c2_n && (!on2 || plat_cpu2_wait() != 0)) {   /* it didn't take it, or dropped it: here, then */
        for (j = 0; j < c2_n; j++)
            sv_ctx[c2_list[j]].tmp = sv_tmp[0];
        c2_job(0);
        two_cores = 0;
    }
    for (j = 0; j < NTRACK; j++)         /* (the CPU page: the second core's share, on its own clock) */
        cpu_t2[j] += c2_ticks[j];
    if (c2_n)
        for (i = 0; i < n; i++) {
            snd_l[i] += c2_snd[0][i];
            snd_r[i] += c2_snd[1][i];
            shb_l[i] += c2_shb[0][i];
            shb_r[i] += c2_shb[1][i];
            fx_snd_d[i] += c2_fd[i];
            fx_snd_r[i] += c2_fr[i];
        }
}

/* ---------------------------------------------------------------- the clock --- */
static float s16_acc;                    /* samples into the current 16th */
static volatile uint32_t bar_n;          /* the follower's place: bars since PLAY (from 1), and how far into it */
static volatile float bar_frac;
static int8_t mut[NTRACK][NSTEP];        /* MUTATE: where each step has wandered to, in scale steps */
typedef struct {
    uint32_t at, len;
    int16_t note;
    uint8_t t, slide;
    float vel;
} ev_t;
#define NEV 64
static ev_t evq[NEV];                    /* notes due: ratchets, LATE steps, the arp, the ghost's echoes */
static uint32_t ev_n;
static int32_t arp_notes[NTRACK][4];    /* PLAYS ARP: each such track's chord, played out a 16th a note */
static uint32_t arp_n[NTRACK], arp_i[NTRACK], arp_left[NTRACK];
#define GHOST_LATE 3u                    /* 16ths: PLAYS ECHO's lateness */

static float idm_bpm(void) { return ext_bpm > 0.0f ? ext_bpm * ext_trim : (float)set.bpm; }

static void ev_add(uint32_t t, int32_t note, float vel, uint32_t at, uint32_t len, uint32_t slide)
{
    ev_t *e;
    if (ev_n >= NEV)
        return;
    e = &evq[ev_n++];
    e->t = (uint8_t)t, e->note = (int16_t)note, e->vel = vel, e->at = at, e->len = len, e->slide = (uint8_t)slide;
}

static void ev_fire(const ev_t *e)       /* a note now; a mono track's SLIDE glides its sounding voice there */
{
    uint32_t t = e->t, i;
    if (set.trk[t].mute)
        return;
    if (!trk_poly(t)) {
        if (e->slide) {
            for (i = 0; i < NVOICE; i++) {
                voice_t *v = &vox[i];
                if (v->on && v->trk == t && v->stage < 2u && !v->key) {
                    v->ft = dsp_note_f((float)e->note) / SR;
                    v->kg = 1.0f - dsp_fall(0.002f + (float)set.trk[t].glide * (float)set.trk[t].glide * 0.000025f);
                    v->off = e->at + e->len;
                    trk_glow[t] = 1.0f;
                    return;
                }
            }
        }
        trk_release_at(t, e->at);
    }
    voice_on(t, e->note, e->vel, e->at, e->len, 0, 0.0f);
}

/* a step comes round: its chance, where MUTATE has taken it, the LFO's NOTES; its chord; its hits */
static void play_step(uint32_t t, uint32_t pos, float vel)
{
    track_t *k = &set.trk[t];
    const step_t *s = &k->st[pos];
    float spb = SR * 15.0f / idm_bpm();
    uint32_t r = RATE16[k->rate], n, i, h, rat = s->rat;
    uint32_t span = (uint32_t)((float)r * spb), at0 = smp + (uint32_t)((float)s->late * spb * 0.125f);
    int32_t notes[4], deg, lowest;
    step_t fit;
    if (s->chance < 100u && rnd_u() % 100u >= s->chance)
        return;
    if (k->mutate && rnd_f() * 127.0f < (float)k->mutate * 0.4f) {   /* MUTATE: a step wanders a little, or home */
        uint32_t m = rnd_u() % 8u;
        int32_t o = mut[t][pos];
        if (m < 3u)
            o += 1;
        else if (m < 6u)
            o -= 1;
        else if (m == 6u)
            o = 0;
        else if (rat < 4u && k->mutate > 50u)
            rat++;                       /* (a sudden burst) */
        mut[t][pos] = (int8_t)clamp(o, -4, 4);
    }
    deg = mut[t][pos] + gen_doff[t];     /* (degrees along the scale: MUTATE's, GEN's, the LFO's NOTES) */
    if (k->ltarget == LT_NOTES)
        deg += (int32_t)(trk_lfo[t].out * 7.0f + (trk_lfo[t].out >= 0.0f ? 0.5f : -0.5f));
    n = step_play(t, s, deg, gen_inv[t], notes);
    if (set.lead == LD_TRACK + t && !br_keys) {   /* the leader: its step is the chord (unless the keys hold one) */
        fit = *s;
        for (i = 0; i < n; i++)
            fit.note[i] = (int8_t)notes[i];
        fit.n = (uint8_t)n;
        {
            int32_t root;
            uint32_t col = trk_poly(t) ? step_colour(&fit, &root) : (root = semi_deg(notes[0], 0), 1u);
            brain_set(root, col);
        }
    }
    trk_last_deg[t] = (int8_t)clamp(semi_deg(notes[0], 0), -14, 27);
    lowest = notes[0];
    for (i = 0; i < n; i++)              /* (to the keyboard: the track's octave) */
        notes[i] += trk_base(t) + (int32_t)set.key;
    if (k->plays == PL_ARP) {            /* the arp: holds the chord, plays it out a 16th at a time */
        for (i = 0; i < n; i++)
            arp_notes[t][i] = notes[i];
        arp_n[t] = n;
        arp_i[t] = 0;
        arp_left[t] = (uint32_t)s->gate * r;
        trk_glow[t] = 1.0f;
        return;
    }
    vel *= 1.0f / (1.0f + 0.25f * (float)(n - 1u));   /* (a chord no louder than its notes' worth) */
    for (h = 0; h < rat; h++) {          /* RATCHET: the step's span split into hits, each short */
        uint32_t at = at0 + span * h / rat;
        uint32_t len = rat > 1u ? span / rat / 2u + 1u : (uint32_t)((float)s->gate * (float)span * 0.92f);
        float hv = vel * (h == 0u ? 1.0f : 0.8f);
        if (trk_poly(t) && h == 0u)     /* (the track's last chord lets go as this one arrives) */
            for (i = 0; i < NVOICE; i++)
                if (vox[i].on && vox[i].trk == t && !vox[i].key && (int32_t)(vox[i].off - at) > 0)
                    vox[i].off = at;
        for (i = 0; i < n; i++)
            ev_add(t, notes[i], hv, at, len, s->slide && h == 0u && !trk_poly(t));
    }
    for (i = 0; i < NTRACK; i++)         /* the tracks that echo it: a third up, late */
        if (trk_echo_of(i) == (int)t && !set.trk[i].mute)
            ev_add(i, trk_base(i) + (int32_t)set.key + semi_shift(lowest, 2), vel * 0.7f, at0 + GHOST_LATE * (uint32_t)spb,
               (uint32_t)(spb * 1.5f), 0);
}

static void shatter_tick(float spb);
static volatile uint32_t pat_at;         /* the 16th the playing pattern came in on (its steps count from there) */
static void idm_load_pattern(uint32_t n, uint32_t at)   /* n the tracks' steps (the playing one kept first) */
{
    uint32_t t;
    n %= NPAT;
    for (t = 0; t < NTRACK; t++)
        lane_from(&pat[set.pat][t], &set.trk[t]);
    for (t = 0; t < NTRACK; t++) {
        lane_to(&set.trk[t], &pat[n][t]);
        arp_left[t] = 0;
    }
    memset(mut, 0, sizeof mut);
    set.pat = (uint8_t)n;
    pat_at = at;
    undo_reset = 1;
    set_dirty = 1;
}

static void chain_insert(uint32_t at, uint32_t p, uint32_t reps, uint32_t chord)   /* an entry at at, the rest along */
{
    uint32_t i;
    if (set.song_len >= NCHAIN || at > set.song_len)
        return;
    for (i = set.song_len; i > at; i--)
        set.chain_pat[i] = set.chain_pat[i - 1u], set.chain_rep[i] = set.chain_rep[i - 1u],
        set.chain_chord[i] = set.chain_chord[i - 1u];
    set.chain_pat[at] = (uint8_t)p, set.chain_rep[at] = (uint8_t)reps, set.chain_chord[at] = (uint8_t)chord;
    set.song_len++;
}

static void chain_delete(uint32_t at)    /* the entry at at taken out, the rest moved back */
{
    uint32_t i;
    if (at >= set.song_len)
        return;
    for (i = at; i + 1u < set.song_len; i++)
        set.chain_pat[i] = set.chain_pat[i + 1u], set.chain_rep[i] = set.chain_rep[i + 1u],
        set.chain_chord[i] = set.chain_chord[i + 1u];
    set.song_len--;
    set.chain_pat[set.song_len] = 0, set.chain_rep[set.song_len] = 1, set.chain_chord[set.song_len] = 0;
    if (song_pos >= set.song_len)
        song_pos = 0;
    if (!set.song_len)
        set.song_on = 0;
}

/* ---- ARRANGE: the whole arrangement from one ENERGY curve, eight phrases long (LENGTH 8, 16, 32 or 64 bars). The
 * tracks come in as it rises, the sparsest first (fewest steps: the ground), the busiest last, and go out as it
 * falls; the chords for the brain come from a progression of four, that develops each time round (HARMONY: how
 * much); now and then (PATTERNS: how often) the next pattern, the one most like this one the likeliest. SEL: a new
 * plan; SEL + a key: it all printed into the song (its patterns from that key on, each with its tracks out cleared,
 * the chain from them, the chords) and ARRANGE off ---- */
#define NPHRASE 8
static float arr_ev[NPHRASE];           /* this time round: each phrase's energy */
static uint8_t arr_pp[NPHRASE];         /* each phrase's pattern */
static int8_t arr_prog[4] = {-1, -1, -1, -1};   /* the progression (-1: none yet) */
static volatile uint32_t arr_bar;       /* bars since PLAY */
static volatile uint8_t arr_out[NTRACK];   /* a track ARRANGE has taken out */
static const int8_t PROGS[8][4] = {{0, 5, 2, 6}, {0, 3, 4, 0}, {0, 6, 5, 6}, {0, 3, 6, 2},
                                   {0, 2, 5, 4}, {0, 5, 3, 4}, {0, 4, 5, 3}, {0, 1, 0, 6}};
static uint32_t arr_bars(void) { return 8u << gc.a_len; }
static uint32_t arr_phrase_bars(void) { return arr_bars() / NPHRASE; }
static int pat_has(uint32_t p)          /* a pattern with something in it */
{
    uint32_t t, i;
    for (t = 0; t < NTRACK; t++)
        for (i = 0; i < NSTEP; i++)
            if (p == set.pat ? set.trk[t].st[i].on : pat[p][t].st[i].on)
                return 1;
    return 0;
}
static const step_t *pat_step(uint32_t p, uint32_t t, uint32_t i)
{
    return p == set.pat ? &set.trk[t].st[i] : &pat[p][t].st[i];
}
static uint32_t arr_mask(uint32_t p, float e)   /* the tracks in, pattern p at energy e: the sparsest first */
{
    uint32_t t, u, n = 0, cnt[NTRACK], m = 0, i;
    for (t = 0; t < NTRACK; t++) {
        cnt[t] = 0;
        for (i = 0; i < NSTEP; i++)
            cnt[t] += pat_step(p, t, i)->on;
        n += cnt[t] && !set.trk[t].mute;
    }
    for (t = 0; t < NTRACK; t++) {
        uint32_t rank = 0;
        if (!cnt[t] || set.trk[t].mute)
            continue;
        for (u = 0; u < NTRACK; u++)
            if (u != t && cnt[u] && !set.trk[u].mute && (cnt[u] < cnt[t] || (cnt[u] == cnt[t] && u < t)))
                rank++;
        if (e + 0.001f >= (float)rank / (float)n)
            m |= 1u << t;
    }
    return m;
}
static uint32_t arr_pick_pattern(uint32_t from)   /* PATTERNS: another, the most alike the likeliest */
{
    uint32_t p, w[NPAT], tot = 0, t, i, r;
    for (p = 0; p < NPAT; p++) {
        w[p] = 0;
        if (p == from || !pat_has(p))
            continue;
        w[p] = 1;
        for (t = 0; t < NTRACK; t++)
            for (i = 0; i < NSTEP; i++)
                w[p] += pat_step(p, t, i)->on && pat_step(from, t, i)->on;
        tot += w[p];
    }
    if (!tot)
        return from;
    r = rnd_u() % tot;
    for (p = 0; p < NPAT; p++) {
        if (r < w[p])
            return p;
        r -= w[p];
    }
    return from;
}
static void arr_plan(void)               /* a time round: the energies, the patterns, the progression developed */
{
    uint32_t ph, a = set.pat, b;
    float h = (float)gc.a_harm / 127.0f, e = arr_ev[NPHRASE - 1] > 0.0f ? arr_ev[NPHRASE - 1] : 0.3f;
    for (ph = 0; ph < NPHRASE; ph++) {
        switch (gc.a_shape) {
        case AS_BUILD:                   /* up, then all of it for the last three */
            e = fm_minf(1.0f, (float)(ph + 1u) / 6.0f);
            break;
        case AS_ARC:
            e = fm_sinf(3.14159265f * ((float)ph + 0.5f) / (float)NPHRASE);
            break;
        case AS_WAVES:                   /* up and down twice */
            e = 0.5f - 0.5f * fm_cosf(6.2831853f * (float)ph / 4.0f);
            break;
        default:                         /* DRIFT: a walk */
            e += (rnd_f() - 0.5f) * 0.6f;
            break;
        }
        arr_ev[ph] = fm_maxf(0.12f, fm_minf(1.0f, e));
    }
    if (gc.a_pats && !set.song_on && rnd_f() * 127.0f < (float)gc.a_pats)
        a = arr_pick_pattern(set.pat);
    b = gc.a_pats && !set.song_on && rnd_f() * 127.0f < (float)gc.a_pats ? arr_pick_pattern(a) : a;
    for (ph = 0; ph < NPHRASE; ph++)
        arr_pp[ph] = (uint8_t)(ph < NPHRASE / 2u ? a : b);
    if (gc.a_harm) {                     /* the progression: a new one, or developed (HARMONY: how often, how far) */
        if (arr_prog[0] < 0) {
            uint32_t q = rnd_u() % 8u, i;
            for (i = 0; i < 4u; i++)
                arr_prog[i] = PROGS[q][i];
        } else if (rnd_f() < h) {
            uint32_t i = 1u + rnd_u() % 3u, j = 1u + rnd_u() % 3u;
            int8_t c;
            switch (rnd_u() % (h > 0.6f ? 4u : 3u)) {
            case 0:                      /* two swapped */
                c = arr_prog[i], arr_prog[i] = arr_prog[j], arr_prog[j] = c;
                break;
            case 1:                      /* one a third away */
                arr_prog[i] = (int8_t)((arr_prog[i] + (rnd_u() & 1u ? 2 : 5)) % 7);
                break;
            case 2:                      /* a new one, from the book */
                for (j = 0; j < 4u; j++)
                    arr_prog[j] = PROGS[rnd_u() % 8u][j];
                arr_prog[0] = 0;
                break;
            default:                     /* all of it moved, along the scale */
                c = (int8_t)(1 + rnd_u() % 6u);
                for (j = 0; j < 4u; j++)
                    arr_prog[j] = (int8_t)((arr_prog[j] + c) % 7);
                break;
            }
        }
    }
}
static int32_t arr_chord(uint32_t ph)    /* the chord of phrase ph (-1: none); fewer when HARMONY's low */
{
    if (!gc.a_harm || arr_prog[0] < 0)
        return -1;
    return arr_prog[gc.a_harm < 45u ? (ph & 1u) : ph & 3u];
}
static void arr_turn(void)               /* audio interrupt, a bar: a phrase's start, the plan made good */
{
    uint32_t b = arr_bar % arr_bars(), pb = arr_phrase_bars(), ph = b / pb, t, m;
    if (!gc.a_shape || !playing)
        return;
    arr_bar++;
    if (b % pb)
        return;
    if (!ph)
        arr_plan();
    if (!set.song_on && arr_pp[ph] != set.pat && pat_next < 0)
        idm_load_pattern(arr_pp[ph], s16);
    m = arr_mask(set.pat, arr_ev[ph]);
    for (t = 0; t < NTRACK; t++)
        arr_out[t] = (uint8_t)!(m >> t & 1u);
    if (arr_chord(ph) >= 0 && set.lead && !(set.song_on && set.chain_chord[song_pos]))
        brain_set(arr_chord(ph), br_col);
}
static uint32_t arr_print(uint32_t from) /* SEL + a key: the plan into the song, its patterns from slot from on */
{
    uint32_t ph, q, t, i, used = 0, slot[NPHRASE], key[NPHRASE], nslot = 0, src = 0;
    uint16_t made_key[NPAT];
    uint8_t made_slot[NPAT];
    for (ph = 0; ph < NPHRASE; ph++)
        src |= 1u << arr_pp[ph];
    for (ph = 0; ph < NPHRASE; ph++) {   /* each phrase: its pattern with the tracks out cleared, one slot each kind */
        uint32_t p = arr_pp[ph], m = arr_mask(p, arr_ev[ph]);
        key[ph] = p << 8 | m;
        slot[ph] = p;
        for (q = 0; q < nslot && made_key[q] != key[ph]; q++)
            ;
        if (q < nslot) {                 /* (this kind made already) */
            slot[ph] = made_slot[q];
            continue;
        }
        while (from + used < NPAT && (src >> (from + used) & 1u))   /* (never over a pattern it reads) */
            used++;
        if (from + used >= NPAT)
            continue;                    /* (no room: the pattern whole) */
        slot[ph] = from + used++;
        made_key[nslot] = (uint16_t)key[ph];
        made_slot[nslot++] = (uint8_t)slot[ph];
        for (t = 0; t < NTRACK; t++) {
            lane_t l;
            if (p == set.pat)
                lane_from(&l, &set.trk[t]);
            else
                l = pat[p][t];
            if (!(m >> t & 1u))
                for (i = 0; i < NSTEP; i++)
                    l.st[i].on = 0;
            if (slot[ph] == set.pat)
                lane_to(&set.trk[t], &l);
            else
                pat[slot[ph]][t] = l;
        }
    }
    set.song_len = 0;
    for (ph = 0; ph < NPHRASE; ph++) {   /* the chain: a phrase an entry, its chord */
        int32_t c = arr_chord(ph);
        set.chain_pat[ph] = (uint8_t)slot[ph];
        set.chain_rep[ph] = (uint8_t)arr_phrase_bars();
        set.chain_chord[ph] = (uint8_t)(c >= 0 ? c + 1 : 0);
        set.song_len++;
    }
    set.song_on = 1;
    gc.a_shape = AS_OFF;
    memset((void *)arr_out, 0, sizeof arr_out);
    set_dirty = 1;
    return nslot;
}

static void idm_song_turn(void)
{
    if (set.song_on && set.song_len) {
        if (!song_started) {
            song_started = 1;
            song_pos = song_from < set.song_len ? song_from : 0u;
            song_rep = 0;
        } else if (++song_rep >= set.chain_rep[song_pos]) {
            song_rep = 0;
            song_pos = (uint8_t)((song_pos + 1u) % set.song_len);
        } else
            return;
        idm_load_pattern(set.chain_pat[song_pos], s16);   /* (each entry from its top) */
        if (set.chain_chord[song_pos])
            brain_set((int32_t)set.chain_chord[song_pos] - 1, br_col);
        pat_next = -1;
    } else if (pat_next >= 0) {
        idm_load_pattern((uint32_t)pat_next, s16);
        pat_next = -1;
    }
}

/* ---- BREAKS: GAPS: now and then (GAPS: how often) a bar ends in silence, an 8th to the whole bar (LENGTH the
 * longest), all of it cut but the echoes (KEEP TAILS), the bass (BASS), or one track (ONE) ---- */
static volatile uint8_t gap_from = 16;   /* this bar: the 16th the gap starts on (16: none) */
static volatile int8_t gap_keep_t = -1;  /* the track it keeps (-1: none) */
static void gap_plan(void)               /* audio interrupt, a bar's start */
{
    static const uint8_t LEN16[4] = {2, 4, 8, 16};
    uint32_t t, n = 0, c[NTRACK];
    gap_from = 16;
    if (!gc.gaps || rnd_f() * 127.0f >= (float)gc.gaps * 0.6f)
        return;
    gap_from = (uint8_t)(16u - LEN16[rnd_u() % (gc.gap_len + 1u)]);
    gap_keep_t = -1;
    for (t = 0; t < NTRACK; t++)         /* the tracks playing (the ones it could keep) */
        if (!set.trk[t].mute && !arr_out[t] && set.trk[t].len) {
            uint32_t i, on = 0;
            for (i = 0; i < set.trk[t].len; i++)
                on |= set.trk[t].st[i].on;
            if (on)
                c[n++] = t;
        }
    if (gc.gap_keep == GK_ONE && n)
        gap_keep_t = (int8_t)c[rnd_u() % n];
    else if (gc.gap_keep == GK_BASS)
        for (t = 0; t < n && gap_keep_t < 0; t++)
            if (set.trk[c[t]].fam == F_BASS)
                gap_keep_t = (int8_t)c[t];
}
static void gap_cut(void)                /* audio interrupt, the gap's start: what's sounding let go, quickly */
{
    uint32_t i;
    for (i = 0; i < NVOICE; i++) {
        voice_t *v = &vox[i];
        if (!v->on || v->key || (int)v->trk == gap_keep_t)
            continue;
        v->off = smp;
        v->kr = dsp_fall(0.006f);
    }
}

static void idm_bar_turn(void)           /* audio interrupt, a bar's first 16th: the song moves on, or the queued one;
                                          * CELLS a generation; DRIFT; ARRANGE; GAPS */
{
    uint32_t t;
    if (playing)
        gap_plan();
    if (playing && s16)
        cells_step();
    for (t = 0; t < NTRACK && gc.drift; t++)   /* DRIFT: a playing track's sound wanders, now and then */
        if (!set.trk[t].mute && rnd_f() < (float)gc.drift / 127.0f * 0.45f) {
            uint32_t i = 1u + rnd_u() % (NSND - 1u);   /* (not its table or ratio) */
            drift_off[t][i] = (int8_t)clamp((int32_t)drift_off[t][i] + rnd_span(5), -40, 40);
        }
    idm_song_turn();
    arr_turn();
}

static void idm_tick(void)               /* audio interrupt: one 16th */
{
    uint32_t t, j;
    float spb = SR * 15.0f / idm_bpm();
    if (s16 % 16u == 0u)
        idm_bar_turn();
    if (s16 % 16u == gap_from)           /* GAPS: here it goes quiet */
        gap_cut();
    shatter_tick(spb);
    for (j = 0; j < NTRACK; j++) {       /* (a leading track first: the others follow its chord at once) */
        uint32_t lt = set.lead >= LD_TRACK ? (uint32_t)set.lead - LD_TRACK : 0u, t = j == 0u ? lt : j <= lt ? j - 1u : j;
        const track_t *k = &set.trk[t];
        uint32_t r = RATE16[k->rate], pos, p16 = s16 - pat_at;
        if (p16 % r)
            continue;
        pos = (p16 / r) % k->len;
        if (k->mute || arr_out[t] || (s16 % 16u >= gap_from && (int)t != gap_keep_t))
            continue;
        gen_doff[t] = 0;
        gen_inv[t] = NOINV;
        gen_vel[t] = 1.0f;
        if (gc.g[t].dest) {              /* GEN: its register on, and what it drives */
            const gen_t *g = &gc.g[t];
            uint32_t v;
            if (g->dest >= GD_MOTIF) {   /* MOTIF, CELLS */
                uint32_t src;
                int32_t doff, inv;
                float vm;
                if (g->dest == GD_MOTIF && pos == 0u)
                    motif_next(t);
                if (gen_map(t, pos, &src, &doff, &inv, &vm)) {
                    gen_doff[t] = (int8_t)clamp(doff, -20, 20);
                    gen_inv[t] = (int16_t)inv;
                    play_step(t, src, (float)k->st[src].vel / 127.0f * (pos == 0u ? 1.0f : 0.92f) * vm);
                }
                continue;
            }
            v = gen_tick(t, pos);
            if (g->dest == GD_STEPS) {   /* STEPS: the value under RANGE (doubled) plays, written or not */
                int play = g->range && v < (uint32_t)g->range * 2u + 1u;
                gen_play[t] = (uint16_t)(play ? gen_play[t] | 1u << pos : gen_play[t] & ~(1u << pos));
                if (play)
                    play_step(t, pos, (float)k->st[pos].vel / 127.0f * (pos == 0u ? 1.0f : 0.92f));
                continue;
            }
            if (g->dest == GD_ORDER)
                pos = gen_order(g->range, pos, v, k->len);
            else if (g->dest == GD_NOTES)
                gen_doff[t] = (int8_t)gen_notes(g->range, v);
            else
                gen_vel[t] = 1.0f - (float)g->range / 127.0f * (float)v / 255.0f;
        }
        if (!k->st[pos].on)
            continue;
        play_step(t, pos, (float)k->st[pos].vel / 127.0f * (pos == 0u ? 1.0f : 0.92f) * gen_vel[t]);
    }
    for (t = 0; t < NTRACK; t++)         /* each arp's next note */
        if (arp_left[t]) {
            if (arp_n[t] && !set.trk[t].mute && set.trk[t].plays == PL_ARP)
                ev_add(t, arp_notes[t][arp_i[t] % arp_n[t]] + 12 * (int32_t)((arp_i[t] / arp_n[t]) & 1u),
                       arp_i[t] % arp_n[t] == 0u ? 0.9f : 0.7f, smp, (uint32_t)(spb * 0.8f), 0);
            arp_i[t]++;
            arp_left[t]--;
        }
}

static void idm_place(void)              /* the follower's bar and fraction, from the 16ths */
{
    float spb = SR * 15.0f / idm_bpm(), pos;
    if (!playing || s16 == 0u) {
        bar_n = 0;
        bar_frac = 0.0f;
        return;
    }
    pos = (float)(s16 - 1u) + s16_acc / spb;
    bar_n = (uint32_t)(pos / 16.0f) + 1u;
    bar_frac = pos / 16.0f - (float)(bar_n - 1u);
}

static void trk_lfos(uint32_t n)         /* each track's LFO on a block, and what it does to the voices */
{
    uint32_t t;
    float bpm = idm_bpm();
    for (t = 0; t < NTRACK; t++) {
        const track_t *k = &set.trk[t];
        float o;
        lfo_advance(&trk_lfo[t], k->lrate, LM_FREE, k->lshape, k->ldepth, n, bpm, playing, bar_n, bar_frac);
        o = trk_lfo[t].out;
        trk_cutmul[t] = k->ltarget == LT_FILTER ? fm_exp2f(o * 3.0f) : 1.0f;
        trk_timbre[t] = k->ltarget == LT_TIMBRE ? 1.0f + o : 1.0f;
        trk_pitch[t] = k->ltarget == LT_PITCH ? fm_exp2f(o * 2.0f / 12.0f) : 1.0f;   /* two semitones at the most */
    }
}

/* ---------------------------------------------------------------- SHATTER --- */
/* The whole sound, kept a third of a second back; now and then (SHATTER: how often, how far) a 16th or an 8th of it
 * grabbed and repeated (while it's on: the FX button; off in every scene to start; only the tracks it takes: the
 * mixer's black keys, all of them to start): plainly, each repeat half the last (down to a 64th: it shatters), an octave down, or
 * backwards; for an 8th or a quarter note, then the sound comes back. */
#define SH_N 16384u
static int16_t sh_buf[2][SH_N] PLAT_POOL;
static uint32_t sh_w;                    /* where the next sample is kept */
static struct {
    uint32_t left, start, len, minlen;   /* samples to go; the slice: where (in the buffer), how long */
    float pos, rate;
    uint8_t mode, on;
} sh;
enum { SHM_REPEAT, SHM_HALVE, SHM_DOWN, SHM_BACK, SHM_FREEZE };   /* FREEZE: a grain held, two heads crossing */
static volatile uint8_t sh_flash;        /* (the screens: shattering now) */

static void shatter_tick(float spb)      /* at a 16th: perhaps a new one */
{
    float pr = (float)set.shatter / 127.0f;
    uint32_t len;
    if (set.sh_on && gc.freeze && !sh.on && rnd_f() * 127.0f < (float)gc.freeze * 0.08f) {   /* FREEZE: 20..80 ms of
                                          * it, held for a quarter to a bar, then let go */
        len = (uint32_t)(SR * (0.02f + 0.06f * rnd_f()));
        sh.len = len;
        sh.start = (sh_w + SH_N - len) % SH_N;
        sh.left = (uint32_t)(spb * (float)(4u << (rnd_u() % 3u)));
        sh.mode = SHM_FREEZE;
        sh.rate = 1.0f;
        sh.pos = 0.0f;
        sh.on = 1;
        sh_flash = 1;
        return;
    }
    if (!set.sh_on || !set.shatter || sh.on || rnd_f() > pr * pr * 0.35f + pr * 0.05f)
        return;
    len = (uint32_t)(spb * (rnd_u() % 3u == 0u ? 2.0f : rnd_u() & 1u ? 1.0f : 0.5f));
    if (len > SH_N / 2u)
        len = SH_N / 2u;
    sh.len = len;
    sh.start = (sh_w + SH_N - len) % SH_N;
    sh.left = (uint32_t)(spb * (rnd_u() % 3u == 0u ? 4.0f : 2.0f));
    sh.mode = (uint8_t)(rnd_u() % 4u);
    if (pr < 0.4f && sh.mode == SHM_BACK)
        sh.mode = SHM_REPEAT;
    sh.rate = sh.mode == SHM_DOWN ? 0.5f : sh.mode == SHM_BACK ? -1.0f : 1.0f;
    sh.pos = sh.mode == SHM_BACK ? (float)len - 1.0f : 0.0f;
    sh.minlen = (uint32_t)(spb * 0.25f);
    sh.on = 1;
    sh_flash = 1;
}

static void shatter_run(float *l, float *r, uint32_t n)
{
    uint32_t i;
    for (i = 0; i < n; i++) {
        if (!(sh.on && sh.mode == SHM_FREEZE)) {   /* (frozen: the grain kept, nothing written over it) */
            sh_buf[0][sh_w] = (int16_t)fm_clampf(l[i] * 16000.0f, -32767.0f, 32767.0f);
            sh_buf[1][sh_w] = (int16_t)fm_clampf(r[i] * 16000.0f, -32767.0f, 32767.0f);
            sh_w = (sh_w + 1u) % SH_N;
        }
        if (!sh.on)
            continue;
        if (sh.mode == SHM_FREEZE) {     /* two heads half a grain apart, each faded in and out: it holds, smooth */
            float L = (float)sh.len, p2 = sh.pos + L * 0.5f, w1, w2, wet = fm_clampf((float)sh.left / 256.0f, 0.0f, 1.0f);
            uint32_t a1, a2;
            if (p2 >= L)
                p2 -= L;
            w1 = 1.0f - fm_fabsf(2.0f * sh.pos / L - 1.0f), w2 = 1.0f - fm_fabsf(2.0f * p2 / L - 1.0f);
            a1 = (sh.start + (uint32_t)sh.pos) % SH_N, a2 = (sh.start + (uint32_t)p2) % SH_N;
            l[i] += ((float)sh_buf[0][a1] * w1 + (float)sh_buf[0][a2] * w2) * (1.0f / 16000.0f) * wet - l[i] * wet;
            r[i] += ((float)sh_buf[1][a1] * w1 + (float)sh_buf[1][a2] * w2) * (1.0f / 16000.0f) * wet - r[i] * wet;
        } else {
            uint32_t at = (sh.start + (uint32_t)sh.pos) % SH_N;
            float edge = fm_minf(sh.pos, (float)sh.len - sh.pos), g = fm_clampf(edge / 48.0f, 0.0f, 1.0f);
            float wet = fm_clampf((float)sh.left / 64.0f, 0.0f, 1.0f);   /* (out of it, quickly but not a click) */
            float yl = (float)sh_buf[0][at] * (1.0f / 16000.0f) * g, yr = (float)sh_buf[1][at] * (1.0f / 16000.0f) * g;
            l[i] += (yl - l[i]) * wet;
            r[i] += (yr - r[i]) * wet;
        }
        sh.pos += sh.rate;
        if (sh.pos >= (float)sh.len || sh.pos < 0.0f) {   /* round again: HALVE, the slice halves */
            if (sh.mode == SHM_HALVE && sh.len / 2u >= sh.minlen)
                sh.len /= 2u;
            sh.pos = sh.rate < 0.0f ? (float)sh.len - 1.0f : 0.0f;
        }
        if (--sh.left == 0u)
            sh.on = 0;
    }
}

/* ------------------------------------------------------------------ the sound --- */
static svf_t master_f[2];
static float gain_now;
#define SCOPE_N 224
static int8_t scope[SCOPE_N];
static volatile float out_level;

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i, cpu0 = plat_ticks24(), tx;
    float gain = (float)master_q12 / 4096.0f * 8300000.0f, g = 0.0f, pk = 0.0f;
    int filt = set.cutoff < 127u;
    fx_par_t fp;
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    for (i = 0; i < n; i++)
        snd_l[i] = snd_r[i] = shb_l[i] = shb_r[i] = fx_snd_d[i] = fx_snd_r[i] = 0.0f;
    fx_sent = 0;
    trk_lfos(n);
    {                                    /* the block's timeline: its 16ths (each sets what's due), then what's due */
        uint32_t blk = smp, j, k;
        float spb = SR * 15.0f / idm_bpm(), pos = 0.0f;
        while (playing) {                /* the 16ths that fall in this block, each at its sample */
            float to = spb - s16_acc;
            if (to <= 0.0f) {
                smp = blk + (uint32_t)pos;
                idm_tick();
                s16++;
                s16_acc -= spb;
                if (s16_acc < 0.0f)
                    s16_acc = 0.0f;
                continue;
            }
            if (pos + to >= (float)n) {
                s16_acc += (float)n - pos;
                break;
            }
            pos += to;
            s16_acc += to;
        }
        smp = blk;
        for (;;) {                       /* the notes due in this block, in time order */
            int32_t best = -1;
            uint32_t bat = 0;
            for (j = 0; j < ev_n; j++) {
                int32_t d = (int32_t)(evq[j].at - (blk + n));
                if (d < 0 && (best < 0 || (int32_t)(evq[j].at - bat) < 0)) {
                    best = (int32_t)j;
                    bat = evq[j].at;
                }
            }
            if (best < 0)
                break;
            {
                ev_t e = evq[best];
                evq[best] = evq[--ev_n];
                if ((int32_t)(e.at - blk) < 0)
                    e.at = blk;
                ev_fire(&e);
            }
        }
        (void)k;
        voices_render(n);
        smp = blk + n;
    }
    idm_place();
    {
        float bar_s = 240.0f / idm_bpm();
        fp.dly_frames = (float)set.dly / 16.0f * bar_s * FX_SR;
        fp.fb = (float)set.dfb / 127.0f * 0.85f;
        fp.tone = 0.25f;
        fp.spread = 0.85f;
        fp.size = 0.85f;
        fp.decay = 3.5f;
        fp.damp = 0.35f;
        fp.d2r = 0.3f;
        if (fp.dly_frames > (float)(FX_DLY_MAX - 4u))
            fp.dly_frames = (float)(FX_DLY_MAX - 4u);
        tx = plat_ticks24();
        fx_render(snd_l, snd_r, n, &fp, fx_sent);
        cpu_fx += plat_ticks24() - tx;
    }
    tx = plat_ticks24();
    shatter_run(shb_l, shb_r, n);        /* (the tracks it takes; the delay and reverb ring on through it) */
    cpu_sh += plat_ticks24() - tx;
    for (i = 0; i < n; i++) {
        snd_l[i] += shb_l[i];
        snd_r[i] += shb_r[i];
    }
    if (filt)                            /* FILTER: the master low-pass, 120 Hz .. open */
        g = svf_g(120.0f * fm_exp2f((float)set.cutoff / 127.0f * 7.4f));
    for (i = 0; i < n; i++) {
        float l = snd_l[i], r = snd_r[i];
        if (filt) {
            l = svf_run(&master_f[0], l, g, 1.1f).lp;
            r = svf_run(&master_f[1], r, g, 1.1f).lp;
        }
        if (fm_fabsf(l) > 1.0f || fm_fabsf(r) > 1.0f)   /* (the CPU page counts the clipped) */
            cpu_clip++;
        l = fm_tanhf(l * 1.3f);
        r = fm_tanhf(r * 1.3f);
        if (i < SCOPE_N)
            scope[i] = (int8_t)((l + r) * 60.0f);
        if (fm_fabsf(l) > pk)
            pk = fm_fabsf(l);
        gain_now += (gain - gain_now) * 0.004f;
        lr[2 * i] = (int32_t)(l * gain_now);
        lr[2 * i + 1] = (int32_t)(r * gain_now);
    }
    out_level = pk > out_level * 0.97f ? pk : out_level * 0.97f;
    {                                    /* the CPU page */
        float tot = (float)(plat_ticks24() - cpu0) / CPU_BUDGET * 100.0f;
        uint32_t t, nv = 0, now = plat_ms();
        for (t = 0; t < NVOICE; t++)
            nv += vox[t].on;
        cpu_vox = (uint8_t)nv;
        if (nv > cpu_vox_peak)
            cpu_vox_peak = (uint8_t)nv;
        cpu_avg += (tot - cpu_avg) * 0.02f;
        cpu_avg_fx += ((float)cpu_fx / CPU_BUDGET * 100.0f - cpu_avg_fx) * 0.02f;
        cpu_avg_sh += ((float)cpu_sh / CPU_BUDGET * 100.0f - cpu_avg_sh) * 0.02f;
        if (tot > 100.0f)
            cpu_over++;
        if (tot > 92.0f) {               /* near the edge: the quietest tail (else, over it, the quietest note) goes, fast */
            int32_t pick = -1;
            float best = 1e9f;
            for (t = 0; t < NVOICE; t++) {
                voice_t *v = &vox[t];
                float sc;
                if (!v->on || v->key || (v->stage < 2u && tot < 100.0f))
                    continue;
                sc = v->amp * v->gain + (v->stage < 2u ? 1.0f : 0.0f);
                if (sc < best) {
                    best = sc;
                    pick = (int32_t)t;
                }
            }
            if (pick >= 0) {
                vox[pick].stage = 2;
                vox[pick].kr = 0.995f;   /* (~5 ms) */
                cpu_shed++;
            }
        }
        if (tot > cpu_peak || now - cpu_peak_at > 4000u) {   /* the worst lately, its shares kept */
            cpu_peak = tot;
            cpu_peak_at = now;
            for (t = 0; t < NTRACK; t++)
                cpu_peak_t[t] = (float)(cpu_t[t] + cpu_t2[t]) / CPU_BUDGET * 100.0f;
        }
        for (t = 0; t < NTRACK; t++) {
            cpu_avg_t[t] += ((float)(cpu_t[t] + cpu_t2[t]) / CPU_BUDGET * 100.0f - cpu_avg_t[t]) * 0.02f;
            cpu_t[t] = cpu_t2[t] = 0;
        }
        cpu_fx = cpu_sh = 0;
        cpu_blocks++;
    }
    for (i = 0; i < NTRACK; i++)
        trk_glow[i] *= 0.95f;
}

void app_panic(void)
{
    uint32_t i;
    playing = 0;
    for (i = 0; i < NVOICE; i++)
        vox[i].on = 0;
    memset(arp_left, 0, sizeof arp_left);
    ev_n = 0;
}

static uint32_t idm_sum(const void *p, uint32_t n);
void app_init(void)
{
    uint32_t t;
    if (plat_store_load(OBJ_SETTINGS, &set, sizeof set) != (int)sizeof set || !idm_settings_ok())
        idm_settings_defaults();
    else {                               /* the patterns (one missing or not whole: empty) */
        uint32_t p, ok;
        for (p = 0; p < NPAT; p++) {
            ok = plat_store_load(OBJ_PAT_0 + p, pat[p], sizeof pat[p]) == (int)sizeof pat[p];
            for (t = 0; t < NTRACK && ok; t++)
                ok = (uint32_t)lane_ok(&pat[p][t]);
            for (t = 0; t < NTRACK && !ok; t++)
                lane_blank(&pat[p][t], set.trk[t].rate);
            pat_saved[p] = ok ? idm_sum(pat[p], sizeof pat[p]) : 0u;
        }
        for (t = 0; t < NTRACK; t++)     /* (the playing one: the tracks' own, as saved with the settings) */
            lane_from(&pat[set.pat][t], &set.trk[t]);
    }
    if (plat_store_load(OBJ_GEN, &gc, sizeof gc) != (int)sizeof gc || !gc_ok())
        gc_defaults();
    else
        gc_saved = idm_sum(&gc, sizeof gc);
    for (t = 0; t < NTRACK; t++)
        gen_reg[t] = (uint16_t)(0x9E37u * (t + 1u) | 1u);
    for (t = 0; t < NTRACK; t++)
        trk_pitch[t] = trk_cutmul[t] = trk_timbre[t] = 1.0f;
    wt_init();
    two_cores = plat_cpu2_set(1) == 0;   /* the second core: half the voices (else one core does it all) */
}

static void idm_play_from_top(void)
{
    uint32_t t;
    s16 = 0;
    pat_at = 0;
    song_started = 0;
    s16_acc = SR * 15.0f / idm_bpm();    /* the first 16th at once */
    memset(arp_left, 0, sizeof arp_left);
    ev_n = 0;
    for (t = 0; t < NTRACK; t++)
        trk_centre[t] = 0.0f;
    memset(mut, 0, sizeof mut);
    memset(mo, 0, sizeof mo);            /* (MOTIF: the theme first; CELLS: from the steps) */
    arr_bar = 0;                         /* (ARRANGE: from the top of its curve) */
    gap_from = 16;
    memset((void *)arr_out, 0, sizeof arr_out);
    for (t = 0; t < NTRACK; t++)
        cells[t] = 0;
    rnd_seed = 0x2F6B9A3Du;              /* (the same mutations from the top each time) */
}

static void idm_stop(void)
{
    uint32_t i;
    playing = 0;
    memset(arp_left, 0, sizeof arp_left);
    ev_n = 0;
    for (i = 0; i < NVOICE; i++)
        if (vox[i].key == 0u)
            voice_release(&vox[i]);
}

/* ---- SONGS (GLO, as PULSE's): INIT, the demos, and eight slots of your own. A song: the settings, all sixteen
 * patterns and GEN's (with NOTE, BREAKS, ARRANGE), packed (the patterns XORed with an empty one, then coded in runs: a
 * byte c < 128, c + 1 bytes as they are; c >= 128, one byte c - 125 times) into up to SONG_PARTS objects of a slot,
 * in the store's pool. Loading checks the whole song before anything changes ---- */
#define NENTRY (NSCENE + NSONG)          /* (INIT and the demos, then the slots) */
#define NO_ENTRY 255u
#define SONG_MAGIC 0x53435053u           /* "SCPS" */
#define SONG_NAME 12u
typedef struct {
    uint32_t magic;
    uint16_t set_len, step_len;          /* the sizes when saved: the same, or it isn't loaded */
    uint32_t raw, sum, packed;           /* the bytes unpacked, their FNV-1a; the packed bytes after the header */
    uint8_t bpm, npat, chain, ver;       /* for the list */
    char name[SONG_NAME];
} song_hdr_t;
#define SONG_RAW ((uint32_t)(sizeof set + sizeof pat + sizeof gc))
#define SONG_ROOM (SONG_PARTS * PLAT_STORE_MAX)
static uint8_t song_buf[PLAT_STORE_MAX] __attribute__((aligned(4))) PLAT_POOL;
static lane_t song_blank;                /* (an empty lane, lane_blank's: the patterns XORed with it pack to nothing;
                                          * lane_blank's defaults are part of the format) */
static uint8_t song_raw(uint32_t o)
{
    if (o < sizeof set)
        return ((const uint8_t *)&set)[o];
    o -= (uint32_t)sizeof set;
    if (o < sizeof pat)
        return ((const uint8_t *)pat)[o] ^ ((const uint8_t *)&song_blank)[o % sizeof song_blank];
    return ((const uint8_t *)&gc)[o - (uint32_t)sizeof pat];
}
static void song_poke(uint32_t o, uint8_t v)
{
    if (o < sizeof set) {
        ((uint8_t *)&set)[o] = v;
        return;
    }
    o -= (uint32_t)sizeof set;
    if (o < sizeof pat)
        ((uint8_t *)pat)[o] = v ^ ((const uint8_t *)&song_blank)[o % sizeof song_blank];
    else
        ((uint8_t *)&gc)[o - (uint32_t)sizeof pat] = v;
}
static struct {
    uint32_t slot, part, at, total;
    int count, err;
} sw;
static void song_put(uint8_t b)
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
static void song_pack(void)
{
    uint32_t o = 0, n = SONG_RAW, i;
    while (o < n) {
        uint8_t b = song_raw(o);
        uint32_t r = 1, st, l = 0;
        while (o + r < n && r < 130u && song_raw(o + r) == b)
            r++;
        if (r >= 3u) {
            song_put((uint8_t)(125u + r));
            song_put(b);
            o += r;
            continue;
        }
        st = o;
        while (o < n && l < 128u) {
            uint8_t c = song_raw(o);
            if (o + 2u < n && song_raw(o + 1u) == c && song_raw(o + 2u) == c)
                break;
            o++;
            l++;
        }
        song_put((uint8_t)(l - 1u));
        for (i = st; i < st + l; i++)
            song_put(song_raw(i));
    }
}
static int idm_save_all(void);
static int song_save(uint32_t slot, const char *name)   /* 0 ok, 1 too big, 2 the flash refused, 3 playing, 4 full */
{
    song_hdr_t h;
    uint32_t i, sum = 2166136261u, p;
    const uint8_t *hb = (const uint8_t *)&h;
    if (playing)
        return 3;
    lane_blank(&song_blank, 0);
    if (idm_save_all())
        return 2;
    for (i = 0; i < SONG_RAW; i++)
        sum = (sum ^ song_raw(i)) * 16777619u;
    sw.count = 1;
    sw.total = 0;
    song_pack();
    if (sw.total + sizeof h > SONG_ROOM)
        return 1;
    {
        int room = plat_store_room();    /* (the pool: a sector for each part, every current copy kept) */
        if (room >= 0 && (uint32_t)room < (sw.total + sizeof h + PLAT_STORE_MAX - 1u) / PLAT_STORE_MAX)
            return 4;
    }
    memset(&h, 0, sizeof h);
    h.magic = SONG_MAGIC;
    h.set_len = (uint16_t)sizeof set;
    h.step_len = (uint16_t)sizeof(step_t);
    h.raw = SONG_RAW;
    h.sum = sum;
    h.packed = sw.total;
    h.bpm = set.bpm;
    for (p = 0; p < NPAT; p++)
        h.npat = (uint8_t)(h.npat + (pat_has(p) ? 1u : 0u));
    h.chain = set.song_len;
    h.ver = 1;
    for (i = 0; i < SONG_NAME; i++)
        h.name[i] = name[i];
    sw.count = sw.err = 0;
    sw.slot = slot;
    sw.part = sw.at = sw.total = 0;
    for (i = 0; i < sizeof h; i++)
        song_put(hb[i]);
    song_pack();
    if (!sw.err && plat_store_save(OBJ_SONG_0 + slot * SONG_PARTS + sw.part, song_buf, sw.at))
        sw.err = 1;
    for (i = sw.part + 1u; i < SONG_PARTS && !sw.err; i++)   /* (a longer song's parts from before: gone) */
        plat_store_save(OBJ_SONG_0 + slot * SONG_PARTS + i, song_buf, 0);
    return sw.err ? 2 : 0;
}
static void song_clear(uint32_t slot)
{
    uint32_t i;
    for (i = 0; i < SONG_PARTS; i++)
        plat_store_save(OBJ_SONG_0 + slot * SONG_PARTS + i, song_buf, 0);
}
static struct {
    uint32_t slot, part, at, len;
} sr;
static int song_get(void)
{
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
static int song_head(uint32_t slot, song_hdr_t *h)   /* the slot opened, its header read: 0 a song of this SCAPE */
{
    uint32_t i;
    uint8_t *hb = (uint8_t *)h;
    sr.slot = slot, sr.part = (uint32_t)-1, sr.at = sr.len = 0;
    for (i = 0; i < sizeof *h; i++) {
        int c = song_get();
        if (c < 0)
            return -1;
        hb[i] = (uint8_t)c;
    }
    return h->magic == SONG_MAGIC && h->set_len == sizeof set && h->step_len == sizeof(step_t) && h->raw == SONG_RAW
               ? 0 : -1;
}
static int song_unpack(const song_hdr_t *h, int write)   /* 0: whole and sound (written, if write) */
{
    uint32_t o = 0, sum = 2166136261u, k, n;
    while (o < h->raw) {
        int c = song_get(), b = 0;
        if (c < 0)
            return -1;
        n = c >= 128 ? (uint32_t)c - 125u : (uint32_t)c + 1u;
        if (c >= 128 && (b = song_get()) < 0)
            return -1;
        for (k = 0; k < n; k++) {
            if (c < 128 && (b = song_get()) < 0)
                return -1;
            if (o >= h->raw)
                return -1;
            sum = (sum ^ (uint8_t)b) * 16777619u;
            if (write)
                song_poke(o, (uint8_t)b);
            o++;
        }
    }
    return sum == h->sum ? 0 : -2;
}
static int song_info(uint32_t slot, song_hdr_t *h)
{
    if (plat_store_head(OBJ_SONG_0 + slot * SONG_PARTS, h, sizeof *h) < (int)sizeof *h)
        return -1;
    return h->magic == SONG_MAGIC && h->set_len == sizeof set && h->step_len == sizeof(step_t) ? 0 : -1;
}
static int song_load(uint32_t slot)      /* 0 ok, 1 empty or not whole, 3 playing */
{
    song_hdr_t h;
    uint32_t p, t;
    if (playing)
        return 3;
    lane_blank(&song_blank, 0);
    if (song_head(slot, &h) || song_unpack(&h, 0))   /* (the whole of it checked first) */
        return 1;
    song_head(slot, &h);
    song_unpack(&h, 1);
    if (!idm_settings_ok())
        idm_settings_defaults();
    for (p = 0; p < NPAT; p++)
        for (t = 0; t < NTRACK; t++)
            if (!lane_ok(&pat[p][t]))
                lane_blank(&pat[p][t], set.trk[t].rate);
    if (!gc_ok())
        gc_defaults();
    memset(pat_saved, 0, sizeof pat_saved);
    gc_saved = 0;
    br_deg = -1;
    undo_reset = 1;
    set.song_at = (uint8_t)(NSCENE + slot);
    idm_save_all();
    set_dirty = 0;
    return 0;
}
/* a name for a song (as PULSE's), from seed: one or two made-up words, sometimes a number; capitals, up to SONG_NAME - 1 */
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


/* ------------------------------------------------------------------------ UI --- */
#define SPLASH_MS 1800u
/* The buttons, as PULSE's: each opens its own pages (SELECT turns through them). HOME the song and how it plays;
 * SEQ the selected track's notes and timing; EDIT its sound; ENV its envelopes; LFO its movement; FX the effects
 * (SHATTER, the gaps); GLO the instrument (songs, CPU). ARP: SEQ's GEN */
enum { CTX_HOME, CTX_SEQ, CTX_EDIT, CTX_ENV, CTX_LFO, CTX_FX, CTX_GLO, NCTX };
enum {
    HP_STRATA, HP_MIXER, HP_KEY, HP_BRAIN, HP_CHANCE, HP_ARRANGE, HP_SONG,   /* HOME (the mixer next to the strata: the
                                          * same colours, the same order) */
    EP_ROLL, EP_STEPX, EP_TRACK, EP_GEN,   /* SEQ */
    EP_SOUND, EP_EDGE, EP_VOICE,         /* EDIT: OSC, EDGE, VOICE */
    EP_SHAPE, EP_PITCH,                  /* ENV: AMP, PITCH */
    EP_MOTION, EP_SPRAY,                 /* LFO: LFO, SPRAY */
    HP_FX, HP_BREAKS,                    /* FX */
    GP_SONGS, GP_CPU,                    /* GLO */
    NPG
};
static const char *const PG_NAME[NPG] = {"STRATA", "MIXER", "KEY", "BRAIN", "CHANCE", "ARRANGE", "SONG",
                                         "ROLL", "STEP+", "LOOP", "GEN",
                                         "OSC", "EDGE", "VOICE", "AMP", "PITCH", "LFO", "SPRAY",
                                         "FX", "BREAKS", "SONGS", "CPU"};
#define CTX_MAXPG 7
static const uint8_t CTX_PG[NCTX][CTX_MAXPG] = {
    {HP_STRATA, HP_MIXER, HP_KEY, HP_BRAIN, HP_CHANCE, HP_ARRANGE, HP_SONG},
    {EP_ROLL, EP_STEPX, EP_TRACK, EP_GEN},
    {EP_SOUND, EP_EDGE, EP_VOICE},
    {EP_SHAPE, EP_PITCH},
    {EP_MOTION, EP_SPRAY},
    {HP_FX, HP_BREAKS},
    {GP_SONGS, GP_CPU},
};
static const uint8_t CTX_N[NCTX] = {7, 4, 3, 2, 2, 2, 2};
static struct {
    uint32_t keys, btn, boot, knob_at, msg_until;
    int32_t knob_last;
    char msg[2][20];
    uint32_t fx_at;                      /* the FX button's press (SHATTER: a hold is momentary) */
    uint8_t fx_open;                     /* FX pressed to open its pages: held, SHATTER for as long */
    uint32_t ov_until;                   /* PRESET: the sound shown, until */
    uint32_t demo_at;                    /* GLO DEMOS: when LOAD was first pressed (a second press within 3 s loads) */
    int8_t koct;                         /* OCT-/OCT+: the keys' octave, -3..3 */
    uint8_t song_cur;                    /* SONG: the chain entry the cursor is on (song_len: past the end, to add) */
    int8_t roll_pen, roll_lo;            /* ROLL: the pitch a new note goes in at; the lowest row showing */
    uint8_t ctx, page[NCTX], redraw, cur, chord_key, fx_mom, glo_from, demo, demo_arm, sel_used;   /* sel_used: SEL held
                                          * for something else (PRESET, SPACE): its release clears nothing */   /* cur: the STEPS page's step; chord_key: the last chord key + 1 */
} ui;
static uint32_t pg(void) { return CTX_PG[ui.ctx][ui.page[ui.ctx] % CTX_N[ui.ctx]]; }   /* the page showing */
static void go_page(uint32_t c, uint32_t id)   /* to a context's page */
{
    uint32_t i;
    ui.ctx = (uint8_t)c;
    for (i = 0; i < CTX_N[c]; i++)
        if (CTX_PG[c][i] == id)
            ui.page[c] = (uint8_t)i;
}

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

static int white_index(uint32_t k)       /* the key's place among the white keys, or -1 */
{
    static const uint8_t WK[16] = PLAT_WHITE_KEYS;
    int i;
    for (i = 0; i < 16; i++)
        if (WK[i] == k)
            return i;
    return -1;
}

static void trk_name(char *b, uint32_t t)   /* "T4 CHORD" */
{
    const char *r = FAM_NAME[set.trk[t].fam];
    b[0] = 'T';
    b[1] = (char)('1' + t);
    b[2] = ' ';
    sc_cpy(b + 3, r);
}

static void key_name(char *b)            /* "D MIN" */
{
    sc_cpy(b, NOTE_NAME[set.key]);
    sc_cat(b, " ");
    sc_cat(b, SCALE_ABBR[set.scale]);
}

/* a chord key (white key w, 0..13: degree w): the selected track plays it, held while the key is */
/* REC: the chord keys write into the selected track as they're played. Playing: each to the step nearest when it
 * was pressed (by the track's rate), held for as long as it was held, over what's there (an overdub: the rest stays).
 * Stopped: to the STEPS page's step, and on to the next. */
static uint8_t rec_on;
static struct {
    float at;                            /* the press, in 16ths since PLAY */
    uint8_t on, trk, step;
} rec_key[NKEYS];

static float idm_now16(void)             /* where the clock is, in 16ths since PLAY (between 16ths too) */
{
    float spb = SR * 15.0f / idm_bpm();
    return playing && s16 ? (float)(s16 - 1u) + fm_minf(s16_acc / spb, 1.0f) : 0.0f;
}

static void rec_press(uint32_t k, int w, uint32_t vel)
{
    track_t *tk = &set.trk[set.sel];
    step_t *s;
    uint32_t r = RATE16[tk->rate], pos;
    if (playing) {
        float now = idm_now16();
        pos = ((uint32_t)(fm_maxf(now - (float)pat_at, 0.0f) / (float)r + 0.5f)) % tk->len;
        rec_key[k].at = now;
    } else {
        pos = ui.cur % tk->len;
        ui.cur = (uint8_t)((pos + 1u) % tk->len);
    }
    s = &tk->st[pos];
    step_stamp(set.sel, s, w + 7 * ui.koct, tk->brush, trk_poly(set.sel));
    s->gate = 1;
    s->vel = (uint8_t)clamp((int32_t)(40u + vel * 87u / 127u), 1, 127);
    s->rat = 1, s->chance = 100, s->slide = 0, s->late = 0;
    mut[set.sel][pos] = 0;
    rec_key[k].on = (uint8_t)playing;
    rec_key[k].trk = set.sel;
    rec_key[k].step = (uint8_t)pos;
    set_dirty = 1;
}

static void rec_release(uint32_t k)      /* its length: as long as it was held */
{
    track_t *tk;
    float held;
    if (!rec_key[k].on)
        return;
    rec_key[k].on = 0;
    tk = &set.trk[rec_key[k].trk];
    held = idm_now16() - rec_key[k].at;
    tk->st[rec_key[k].step].gate = (uint8_t)clamp((int32_t)(held / (float)RATE16[tk->rate] + 0.5f), 1, NSTEP);
}

/* UNDO (SEL + OCT-) and REDO (SEL + OCT+), as PULSE's (there, OCT alone): the tracks as they were before the last edit. A frame watches them: the
 * first change after a still moment keeps the still state; once they've been still 0.7 s, that's the next still state.
 * A demo loaded: nothing to undo */
static track_t undo_buf[NTRACK] PLAT_POOL, undo_shadow[NTRACK] PLAT_POOL;
static uint32_t undo_hash, undo_at;
static uint8_t undo_ok, undo_editing, undo_done;
/* ---- CHANCE (as PULSE's): a key rolls the track's (its group's, all) sound, notes or steps, DEPTH how far; SEL
 * takes the last roll back ---- */
static track_t roll_undo[NTRACK];
static uint8_t roll_ok;
static void roll_track(uint32_t t, float d, uint32_t what)
{
    track_t *k = &set.trk[t];
    uint32_t i, n = 0;
    if (what == CW_SOUND || what == CW_ALL) {   /* SOUND: its eight, its drive, a wavetable's warp */
        for (i = 0; i < NSND; i++)
            k->snd[i] = (uint8_t)clamp((int32_t)k->snd[i] + rnd_span((int32_t)(64.0f * d)), 0, 127);
        k->drive = (uint8_t)clamp((int32_t)k->drive + rnd_span((int32_t)(32.0f * d)), 0, 127);
        if (k->engine == E_WT) {
            k->wamt = (uint8_t)clamp((int32_t)k->wamt + rnd_span((int32_t)(64.0f * d)), 0, 127);
            k->wmove = (uint8_t)clamp((int32_t)k->wmove + rnd_span((int32_t)(48.0f * d)), 0, 127);
        }
    }
    for (i = 0; i < k->len; i++)
        n += k->st[i].on;
    if ((what == CW_STEPS || what == CW_ALL) && n) {   /* STEPS: a new rhythm, about as many (none stays none);
                                          * a step that comes on takes the notes of one that was */
        step_t was[NSTEP];
        uint32_t on[NSTEP], m = 0, len = k->len, rot = rnd_u() % len, j;
        int32_t span = (int32_t)((float)len * 0.5f * d + 0.5f);
        memcpy(was, k->st, sizeof was);
        for (i = 0; i < len; i++)
            if (was[i].on)
                on[m++] = i;
        n = (uint32_t)clamp((int32_t)n + rnd_span(span), 1, (int32_t)len);
        for (i = 0; i < len; i++) {
            uint32_t at = (i + rot) % len;
            int hit = (i * n) % len < n;     /* (spread evenly, turned) */
            if (d > 0.5f && (rnd_u() & 255u) < (uint32_t)(d * 60.0f))   /* deep: scattered too */
                hit = !hit;
            if (hit && !was[at].on) {
                j = on[rnd_u() % m];
                k->st[at] = was[j];
            }
            k->st[at].on = (uint8_t)hit;
        }
    }
    if (what == CW_NOTES || what == CW_ALL)   /* NOTES: each step's degree moves (a chord track: its colour, deep) */
        for (i = 0; i < k->len; i++) {
            step_t *st = &k->st[i];
            if (!st->on)
                continue;
            if (trk_poly(t) && st->n > 1u && rnd_f() < d * 0.5f)   /* (a chord: another kind, deep) */
            {
                int32_t root;
                step_colour(st, &root);
                step_stamp(t, st, root, 1u + rnd_u() % (NCOLOUR - 1u), 1);
            }
            step_xform(st, rnd_span(1 + (int32_t)(6.0f * d)), NOINV);
        }
}
static void idm_roll(void)
{
    float d = (float)gc.depth / 127.0f;
    uint32_t t;
    for (t = 0; t < NTRACK; t++)
        roll_undo[t] = set.trk[t];
    roll_ok = 1;
    rnd_seed ^= plat_ms() * 2654435761u + 1u;
    for (t = 0; t < NTRACK; t++)
        if (gc.who == CO_ALL || t == set.sel || (gc.who == CO_GROUP && t / 4u == set.sel / 4u))
            roll_track(t, d, gc.what);
    set_dirty = 1;
}

/* GEN, printed (as PULSE's): the playing pattern copied to slot to, each track GEN drives written as GEN played it
 * last time round, and GEN off there (LOCK, LENGTH, RANGE kept). A variation for the song; on its own slot, GEN made
 * permanent. Returns how many tracks GEN drove */
static uint32_t gen_print(uint32_t to)
{
    uint32_t t, k, n = 0;
    for (t = 0; t < NTRACK; t++) {
        lane_t l, o;
        gen_t *g = &gc.g[t];
        lane_from(&l, &set.trk[t]);
        if (g->dest) {
            o = l;
            for (k = 0; k < l.len; k++) {
                uint32_t v = gen_v[t][k], src;
                step_t *st = &l.st[k];
                int32_t doff, inv;
                float vm;
                if (g->dest >= GD_MOTIF) {   /* MOTIF, CELLS: as they'd play it now */
                    if (gen_map(t, k, &src, &doff, &inv, &vm)) {
                        *st = o.st[src];
                        st->on = 1;
                        step_xform(st, doff, inv);
                        st->vel = (uint8_t)clamp((int32_t)((float)st->vel * vm), 1, 127);
                    } else
                        st->on = 0;
                } else if (g->dest == GD_STEPS)
                    st->on = (uint8_t)(gen_play[t] >> k & 1u);
                else if (g->dest == GD_ORDER)
                    *st = o.st[gen_order(g->range, k, v, l.len)];
                else if (g->dest == GD_NOTES)
                    step_xform(st, gen_notes(g->range, v), NOINV);
                else
                    st->vel = (uint8_t)clamp((int32_t)((float)st->vel * (1.0f - (float)g->range / 127.0f * (float)v / 255.0f)), 1, 127);
            }
            g->dest = GD_OFF;
            n++;
        }
        if (to == set.pat)
            lane_to(&set.trk[t], &l);
        else
            pat[to][t] = l;
    }
    set_dirty = 1;
    return n;
}

static uint32_t idm_sum(const void *p, uint32_t n);
static int idm_save_all(void)            /* SAVE: the settings (the playing pattern in the tracks), then each pattern
                                          * that changed since it was last saved */
{
    uint32_t p, t, h;
    int r;
    for (t = 0; t < NTRACK; t++)
        lane_from(&pat[set.pat][t], &set.trk[t]);
    r = plat_store_save(OBJ_SETTINGS, &set, sizeof set);
    if (!r && (h = idm_sum(&gc, sizeof gc)) != gc_saved) {   /* GEN, CHANCE */
        r = plat_store_save(OBJ_GEN, &gc, sizeof gc);
        if (!r)
            gc_saved = h;
    }
    for (p = 0; p < NPAT && !r; p++)
        if ((h = idm_sum(pat[p], sizeof pat[p])) != pat_saved[p]) {
            r = plat_store_save(OBJ_PAT_0 + p, pat[p], sizeof pat[p]);
            if (!r)
                pat_saved[p] = h;
        }
    return r;
}
static uint32_t idm_sum(const void *p, uint32_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    uint32_t h = 2166136261u, i;
    for (i = 0; i < n; i++)
        h = (h ^ b[i]) * 16777619u;
    return h;
}
static void idm_undo_watch(void)
{
    uint32_t h = idm_sum(set.trk, sizeof set.trk), now = plat_ms();
    if (undo_reset) {
        memcpy(undo_shadow, set.trk, sizeof undo_shadow);
        undo_hash = h;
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

static void idm_chord_key(uint32_t k, int w, uint32_t vel)
{
    uint32_t t = set.sel, n, i;
    int32_t notes[4];
    step_t s;
    memset(&s, 0, sizeof s);
    step_stamp(t, &s, w + 7 * ui.koct, set.trk[t].brush, trk_poly(t));   /* (OCT-/OCT+: the keys an octave down, up) */
    n = s.n;
    for (i = 0; i < n; i++)
        notes[i] = trk_base(t) + (int32_t)set.key + s.note[i];
    for (i = 0; i < NVOICE; i++)         /* (a new chord on a mono track takes over) */
        if (vox[i].on && vox[i].trk == t && (!trk_poly(t) || vox[i].key))
            voice_release(&vox[i]);
    for (i = 0; i < n; i++)
        voice_on(t, notes[i], 0.35f + 0.65f * (float)vel / 127.0f, smp, HELD, k + 1u,
                 n > 1u ? ROLE_DETUNE[set.trk[t].fam] * ((float)i - 0.5f * (float)(n - 1u)) / (float)n * 2.0f : 0.0f);
    trk_last_deg[t] = (int8_t)w;
    ui.chord_key = (uint8_t)(w + 1);
    if (set.lead && !rec_on && pg() != EP_ROLL) {   /* the brain: this chord (not while writing: REC, ROLL) */
        brain_set(w, trk_poly(t) ? set.trk[t].brush : 1u);
        br_keys |= 1u << k;
    }
}

static void idm_key_up(uint32_t k)
{
    uint32_t i;
    br_keys &= ~(1u << k);
    rec_release(k);
    for (i = 0; i < NVOICE; i++)
        if (vox[i].on && vox[i].key == k + 1u) {
            vox[i].key = 0;
            vox[i].off = smp;
            voice_release(&vox[i]);
        }
}

static void step_name(char *b, uint32_t t, int32_t sm)   /* a note's name, at the track's octave: "F#3" */
{
    int32_t m = trk_base(t) + (int32_t)set.key + sm;
    sc_cpy(b, NOTE_NAME[((m % 12) + 12) % 12]);
    b[sc_len(b) + 1] = 0;
    b[sc_len(b)] = (char)('0' + clamp(idiv(m, 12) - 1, 0, 9));
}
/* GLO SONGS: the list (INIT, the demos, the slots), what a SAVE names a song, the key pressed once (again in 3 s) */
static song_hdr_t song_list[NSONG];
static int8_t song_have[NSONG];
static char song_pend[SONG_NAME];
static uint8_t song_curs;
static uint32_t song_seed;
static void spell_in(char *nm, uint32_t len, uint32_t c, int32_t e)   /* the letter at c turned (as PULSE's) */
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
static void songs_pend(void)             /* the name a SAVE gives: the slot's own, or a new one */
{
    uint32_t e = ui.demo;
    if (e >= NSCENE && song_have[e - NSCENE] && song_list[e - NSCENE].name[0])
        memcpy(song_pend, song_list[e - NSCENE].name, SONG_NAME);
    else {
        song_seed = song_seed * 1103515245u + plat_ms() + 12345u;
        idm_song_name(song_seed, song_pend);
    }
    song_curs = 0;
}
static void songs_read(void)
{
    uint32_t i;
    for (i = 0; i < NSONG; i++)
        song_have[i] = (int8_t)(song_info(i, &song_list[i]) == 0);
    songs_pend();
}
static void entry_label(uint32_t e, char *out)
{
    uint32_t i;
    if (e < NSCENE) {
        for (i = 0; SCENE_NAME[e][i]; i++)
            out[i] = SCENE_NAME[e][i];
        out[i] = 0;
        return;
    }
    if (song_have[e - NSCENE] && song_list[e - NSCENE].name[0]) {
        memcpy(out, song_list[e - NSCENE].name, SONG_NAME);
        out[SONG_NAME] = 0;
    } else {
        out[0] = 'S', out[1] = 'O', out[2] = 'N', out[3] = 'G', out[4] = ' ', out[5] = (char)('1' + e - NSCENE), out[6] = 0;
    }
}
static void songs_key(uint32_t w)        /* 0 LOAD, 1 SAVE, 2 CLEAR; INIT and the demos: LOAD only */
{
    char nm[SONG_NAME + 4];
    uint32_t e = ui.demo, slot = e - NSCENE;
    int r;
    entry_label(e, nm);
    if (e < NSCENE && w != 0u) {
        app_say(e ? "THE DEMOS" : "INIT", "STAY AS THEY ARE");
        return;
    }
    if (w != 1u || song_have[slot]) {    /* (a SAVE into an empty slot: at once) */
        if (ui.demo_arm != w + 1u || plat_ms() - ui.demo_at > 3000u) {
            ui.demo_arm = (uint8_t)(w + 1u);
            ui.demo_at = plat_ms();
            app_say(w == 0u ? "AGAIN: REPLACES" : w == 1u ? "AGAIN: OVER" : "AGAIN: CLEARS", w == 0u ? "EVERYTHING" : nm);
            ui.redraw = 1;
            return;
        }
    }
    ui.demo_arm = 0;
    if (w == 0u) {
        if (e < NSCENE) {
            uint32_t was = playing;
            app_panic();
            idm_scene(e);
            set.song_at = (uint8_t)e;
            undo_reset = 1;
            if (was) {
                idm_play_from_top();
                playing = 1;
            }
            set_dirty = 1;
            r = 0;
        } else
            r = song_load(slot);
        if (r == 0)
            ui.cur = 0;
        app_say(r == 0 ? "LOADED" : r == 3 ? "STOP FIRST" : "NOTHING TO LOAD", r == 0 ? nm : "");
    } else if (w == 1u) {
        r = song_save(slot, song_pend);
        if (r == 0) {
            set.song_at = (uint8_t)e;
            set_dirty = 1;
        }
        memcpy(nm, song_pend, SONG_NAME);
        nm[SONG_NAME] = 0;
        app_say(r == 0 ? "SAVED" : r == 1 ? "TOO BIG" : r == 3 ? "STOP FIRST" : r == 4 ? "SONGS FULL" : "NOT SAVED",
                r == 0 ? nm : r == 4 ? "CLEAR ONE" : "");
    } else {
        song_clear(slot);
        if (set.song_at == e)
            set.song_at = (uint8_t)NO_ENTRY;
        app_say("CLEARED", nm);
    }
    songs_read();
    ui.redraw = 1;
}
static uint8_t bump(uint8_t v, int32_t e, int32_t lo, int32_t hi) { return (uint8_t)clamp((int32_t)v + e, lo, hi); }

static void idm_knob(uint32_t i, int32_t e)   /* K1..K4: whatever the page shows */
{
    track_t *k = &set.trk[set.sel];
    int32_t one = e > 0 ? 1 : -1;
    if (pg() >= GP_SONGS) {
        if (pg() == GP_CPU && i == 0u)   /* CPU: K1 the counts back to 0 */
            cpu_over = cpu_clip = cpu_shed = 0, cpu_vox_peak = 0, cpu_peak = 0.0f;
        else if (pg() == GP_SONGS) {     /* SONGS: K1 the entry; K2 a name rolled, K3 K4 spelled (a slot) */
            if (i == 0u) {
                ui.demo = (uint8_t)clamp((int32_t)ui.demo + e, 0, (int32_t)NENTRY - 1);
                ui.demo_arm = 0;
            } else if (ui.demo >= NSCENE && i == 1u) {
                song_seed += (uint32_t)one;
                idm_song_name(song_seed, song_pend);
            } else if (ui.demo >= NSCENE && i == 2u)
                song_curs = (uint8_t)clamp((int32_t)song_curs + one, 0, (int32_t)SONG_NAME - 2);
            else if (ui.demo >= NSCENE && i == 3u) {
                spell_in(song_pend, SONG_NAME - 1u, song_curs, e);
                song_pend[SONG_NAME - 1u] = 0;
            }
        }
        ui.knob_at = plat_ms();
        ui.knob_last = (int32_t)i;
        ui.redraw = 1;
        return;
    }
    if (pg() <= HP_SONG || pg() == HP_FX || pg() == HP_BREAKS) {   /* (HOME's pages, FX's) */
        if (pg() == HP_MIXER) {   /* K1..K4: four tracks' levels; SEL held: their SPACE (the send) */
            uint32_t t = (set.sel / 4u) * 4u + i;
            if (plat_buttons() & 1u << B_SEL) {
                set.trk[t].send = bump(set.trk[t].send, e * 4, 0, 127);
                ui.sel_used = 1;
            }
            else
                set.trk[t].level = bump(set.trk[t].level, e * 4, 0, 127);
        } else if (pg() == HP_SONG) {   /* CURSOR PATTERN REPEATS LENGTH (as PULSE); SEL held: K3 the
                                          * entry's CHORD for the brain, K4 a copy of the entry in (right), it out (left) */
            uint32_t c = ui.song_cur, selh = plat_buttons() >> B_SEL & 1u;
            if (i == 0u)
                ui.song_cur = (uint8_t)clamp((int32_t)c + e, 0, set.song_len < NCHAIN ? set.song_len : NCHAIN - 1);
            else if (i == 3u && selh) {
                ui.sel_used = 1;
                if (one > 0 && c < set.song_len)
                    chain_insert(c, set.chain_pat[c], set.chain_rep[c], set.chain_chord[c]);
                else if (one < 0)
                    chain_delete(c);
                if (ui.song_cur > set.song_len)
                    ui.song_cur = set.song_len;
            } else if (i == 3u) {
                uint32_t q;
                set.song_len = (uint8_t)clamp((int32_t)set.song_len + one, 0, NCHAIN);
                for (q = set.song_len; q < NCHAIN; q++)   /* entries past the end start fresh */
                    set.chain_pat[q] = 0, set.chain_rep[q] = 1, set.chain_chord[q] = 0;
                if (ui.song_cur > set.song_len)
                    ui.song_cur = set.song_len;
                if (!set.song_len)
                    set.song_on = 0;
            } else if (c < set.song_len) {
                if (i == 1u)
                    set.chain_pat[c] = (uint8_t)(((int32_t)set.chain_pat[c] + e % NPAT + NPAT) % NPAT);
                else if (i == 2u && selh) {
                    set.chain_chord[c] = bump(set.chain_chord[c], one, 0, 7);
                    ui.sel_used = 1;
                } else if (i == 2u)
                    set.chain_rep[c] = bump(set.chain_rep[c], e, 1, 16);
            }
        } else if (pg() == HP_BREAKS) {   /* GAPS LENGTH KEEP FREEZE */
            if (i == 0u)
                gc.gaps = bump(gc.gaps, e * 2, 0, 127);
            else if (i == 1u)
                gc.gap_len = bump(gc.gap_len, one, 0, 3);
            else if (i == 2u)
                gc.gap_keep = bump(gc.gap_keep, one, 0, NGK - 1);
            else
                gc.freeze = bump(gc.freeze, e * 2, 0, 127);
        } else if (pg() == HP_ARRANGE) {   /* SHAPE LENGTH HARMONY PATTERNS */
            if (i == 0u) {
                uint32_t was = gc.a_shape;
                gc.a_shape = bump(gc.a_shape, one, 0, NAS - 1);
                if (!gc.a_shape)
                    memset((void *)arr_out, 0, sizeof arr_out);
                else if (gc.a_shape != was) {   /* (a new curve: planned now, from its top at the next bar) */
                    arr_plan();
                    arr_bar = 0;
                }
            } else if (i == 1u) {
                gc.a_len = bump(gc.a_len, one, 0, 3);
                arr_bar = 0;
            } else if (i == 2u) {
                gc.a_harm = bump(gc.a_harm, e * 2, 0, 127);
                if (gc.a_shape)
                    arr_plan();
            } else
                gc.a_pats = bump(gc.a_pats, e * 2, 0, 127);
        } else if (pg() == HP_CHANCE) {   /* DEPTH WHAT WHO DRIFT (as PULSE's) */
            if (i == 0u)
                gc.depth = bump(gc.depth, e * 2, 0, 127);
            else if (i == 1u)
                gc.what = bump(gc.what, one, 0, NCW - 1);
            else if (i == 2u)
                gc.who = bump(gc.who, one, 0, NCO - 1);
            else {
                gc.drift = bump(gc.drift, e * 2, 0, 127);
                if (!gc.drift)           /* (off: the sounds home) */
                    memset(drift_off, 0, sizeof drift_off);
            }
        } else if (pg() == HP_BRAIN) {   /* LEADS FOLLOWS CHORD ALL */
            if (i == 0u)
                set.lead = (uint8_t)(((int32_t)set.lead + one + NLEAD) % NLEAD);
            else if (i == 1u)
                set.trk[set.sel].follow = (uint8_t)(((int32_t)set.trk[set.sel].follow + one + NFOLLOW) % NFOLLOW);
            else if (i == 2u)            /* the chord by hand (-: none, all as written) */
            {
                int32_t d = clamp((int32_t)br_deg + one, -1, 6);
                if (d < 0)
                    br_deg = -1, br_new = 1;
                else
                    brain_set(d, br_col);
            }
            else {                       /* every track at once */
                uint32_t t, f = (uint32_t)(((int32_t)set.trk[set.sel].follow + one + NFOLLOW) % NFOLLOW);
                for (t = 0; t < NTRACK; t++)
                    set.trk[t].follow = (uint8_t)f;
            }
        } else if (pg() == HP_FX) {   /* DELAY FEEDBK SHATTER FILTER */
            if (i == 0u)
                set.dly = bump(set.dly, one, 1, 4);
            else if (i == 1u)
                set.dfb = bump(set.dfb, e * 4, 0, 127);
            else if (i == 2u)
                set.shatter = bump(set.shatter, e * 4, 0, 127);
            else
                set.cutoff = bump(set.cutoff, e * 4, 0, 127);
        } else if (i == 0u) {
            set.key = (uint8_t)(((int32_t)set.key + one + 12) % 12);
            ui.chord_key = 0;
        } else if (i == 1u)
            set.scale = (uint8_t)(((int32_t)set.scale + one + NSCALE) % NSCALE);
        else if (i == 2u)
            set.bpm = bump(set.bpm, e, 40, 200);
        else if (pg() == HP_KEY) {    /* KEY's LOCK: notes kept to the scale, or free */
            set.lock = (uint8_t)(e > 0);
            app_say("LOCK", set.lock ? "NOTES IN THE SCALE" : "ANY NOTE");
        } else
            set.cutoff = bump(set.cutoff, e * 4, 0, 127);
    } else {
        step_t *s = &k->st[ui.cur];
        switch (pg()) {
        case EP_ROLL: {                  /* ROLL: STEP NOTE HOLD VEL; SEL held: the step moved along, its notes up or
                                          * down the scale together, the chord kind (a chord restamped) */
            uint32_t selh = plat_buttons() >> B_SEL & 1u;
            if (selh)
                ui.sel_used = 1;
            if (i == 0u && selh) {       /* the step, moved along (swapped with what's there) */
                uint32_t to = (uint32_t)(((int32_t)ui.cur + one + (int32_t)k->len) % (int32_t)k->len);
                step_t tmp = k->st[to];
                k->st[to] = *s, *s = tmp;
                ui.cur = (uint8_t)to;
            } else if (i == 0u) {
                const step_t *ns;
                uint32_t j, best = 0;
                ui.cur = (uint8_t)((((int32_t)ui.cur + e) % (int32_t)k->len + (int32_t)k->len) % (int32_t)k->len);
                ns = &k->st[ui.cur];     /* (onto notes: the cursor to the nearest of them) */
                for (j = 1; ns->on && j < ns->n; j++)
                    if (abs32(ns->note[j] - ui.roll_pen) < abs32(ns->note[best] - ui.roll_pen))
                        best = j;
                if (ns->on)
                    ui.roll_pen = ns->note[best];
            } else if (i == 1u && selh) {  /* the step's notes, together */
                if (s->on) {
                    uint32_t j;
                    if (set.lock)
                        step_xform(s, one, NOINV);
                    else
                        for (j = 0; j < s->n; j++)
                            s->note[j] = (int8_t)clamp(s->note[j] + one, -48, 60);
                    ui.roll_pen = s->note[0];
                }
            } else if (i == 1u) {        /* the cursor's pitch (on a note: the note goes with it) */
                int32_t was = ui.roll_pen, to = set.lock ? semi_shift(semi_snap(was), one) : was + one;
                uint32_t j;
                to = clamp(to, -36, 48);
                for (j = 0; s->on && j < s->n; j++)
                    if (s->note[j] == was) {
                        s->note[j] = (int8_t)to;
                        step_tidy(s);
                        break;
                    }
                ui.roll_pen = (int8_t)to;
            } else if (i == 2u && selh) {   /* the chord kind (the keys' too): a chord here restamped in it */
                k->brush = (uint8_t)(((int32_t)k->brush + one + NCOLOUR) % NCOLOUR);
                if (s->on && s->n > 1u) {
                    int32_t root;
                    step_colour(s, &root);
                    step_stamp(set.sel, s, root, k->brush, 1);
                }
            } else if (i == 2u)
                s->gate = bump(s->gate, one, 1, NSTEP);
            else
                s->vel = bump(s->vel, e * 4, 1, 127);
            set_dirty = 1;
            break;
        }
        case EP_STEPX:
            if (i == 0u)
                s->rat = bump(s->rat, e, 1, 4);
            else if (i == 1u)
                s->chance = bump(s->chance, e * 5, 0, 100);
            else if (i == 2u)
                s->slide = (uint8_t)(e > 0);
            else
                s->late = bump(s->late, e, 0, 7);
            break;
        case EP_SOUND:                   /* OSC: the tone (ratio/wave/table, index/envmod/position, feedback/reso, filter) */
            k->snd[OSC_IDX[i]] = bump(k->snd[OSC_IDX[i]], e * (i == 0u && k->engine == E_FM ? 8 : i == 0u && k->engine == E_WT ? 16 : 3), 0, 127);
            break;
        case EP_EDGE:
            if (i == 0u)
                k->wtype = (uint8_t)(((int32_t)k->wtype + one + NWARP) % NWARP);
            else if (i == 1u)
                k->wamt = bump(k->wamt, e * 4, 0, 127);
            else if (i == 2u)
                k->wmove = bump(k->wmove, e * 4, 0, 127);
            else
                k->drive = bump(k->drive, e * 4, 0, 127);
            break;
        case EP_MOTION:
            if (i == 0u)
                k->lshape = (uint8_t)(((int32_t)k->lshape + one + NSHAPE) % NSHAPE);
            else if (i == 1u)
                k->lrate = (int8_t)clamp((int32_t)k->lrate + one, LFO_RATE_MIN, LFO_RATE_MAX);
            else if (i == 2u)
                k->ldepth = (int8_t)clamp((int32_t)k->ldepth + e * 3, -63, 63);
            else
                k->ltarget = (uint8_t)(((int32_t)k->ltarget + one + NLTARGET) % NLTARGET);
            break;
        case EP_VOICE:
            if (i == 0u)
                k->engine = (uint8_t)(((int32_t)k->engine + one + NENGINE) % NENGINE);
            else if (i == 1u)
                k->glide = bump(k->glide, e * 4, 0, 127);
            else if (i == 2u)
                k->crush = bump(k->crush, e * 4, 0, 127);
            else
                k->mutate = bump(k->mutate, e * 4, 0, 127);
            break;
        case EP_SHAPE:                   /* AMP: ATTACK DECAY SUSTAIN RELEASE */
            k->snd[AMP_IDX[i]] = bump(k->snd[AMP_IDX[i]], e * 3, 0, 127);
            break;
        case EP_PITCH:                   /* PITCH: each note swooping home; how long */
            if (i == 0u)
                gc.p_amt[set.sel] = (int8_t)clamp((int32_t)gc.p_amt[set.sel] + one, -48, 48);
            else if (i == 1u)
                gc.p_time[set.sel] = bump(gc.p_time[set.sel], e * 2, 0, 127);
            break;
        case EP_SPRAY:                   /* SPRAY: each note its own; WIDTH: its own place */
            if (i == 0u)
                gc.spray[set.sel] = bump(gc.spray[set.sel], e * 2, 0, 127);
            else if (i == 1u)
                gc.width[set.sel] = bump(gc.width[set.sel], e * 2, 0, 127);
            break;
        case EP_GEN: {                   /* GEN: LOCK LENGTH DEST RANGE (as PULSE's) */
            gen_t *g = &gc.g[set.sel];
            if (i == 0u)
                g->lock = bump(g->lock, e * 2, 0, 127);
            else if (i == 1u)
                g->len = bump(g->len, one, 2, 16);
            else if (i == 2u) {
                uint32_t was = g->dest;
                g->dest = bump(g->dest, one, 0, NGD - 1);
                if (g->dest == GD_MOTIF && was != GD_MOTIF)
                    memset(&mo[set.sel], 0, sizeof mo[0]);
                if (g->dest == GD_CELLS && was != GD_CELLS)
                    cells_seed(set.sel);
                if (g->dest == GD_STEPS && was != GD_STEPS) {   /* (STEPS: starting from what was playing) */
                    uint32_t j, m = 0;
                    for (j = 0; j < NSTEP; j++)
                        m |= (uint32_t)k->st[j].on << j;
                    gen_play[set.sel] = (uint16_t)m;
                }
            } else
                g->range = bump(g->range, e * 2, 0, 127);
            break;
        }
        default:
            if (i == 0u) {
                k->len = bump(k->len, e, 1, NSTEP);
                if (ui.cur >= k->len)
                    ui.cur = 0;
            } else if (i == 1u)
                k->rate = bump(k->rate, one, 0, NRATE - 1);
            else if (i == 2u)
                k->oct = bump(k->oct, one, 1, 6);
            else {                       /* PLAYS: MONO POLY ARP, then ECHO of each other track */
                int32_t pl = (int32_t)k->plays;
                do
                    pl = (pl + one + (int32_t)NPLAYS) % (int32_t)NPLAYS;
                while (pl == PL_ECHO + (int32_t)set.sel);
                k->plays = (uint8_t)pl;
                trk_release(set.sel);
                arp_left[set.sel] = 0;
            }
            break;
        }
    }
    set_dirty = 1;
    ui.knob_at = plat_ms();
    ui.knob_last = (int32_t)i;
    ui.redraw = 1;
}

static void idm_midi_in(void)            /* MIDI in: the clock (another unit leading), START, CONTINUE, STOP */
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = pkt >> 8 & 0xFFu, t;
#ifdef PLAT_HOST
        t = plat_ms() * 24000u;
#else
        t = plat_midi_in_t24();
#endif
        if (st == 0xFAu || st == 0xFBu) {
            if (st == 0xFAu)
                idm_play_from_top();
            clockin_start(st == 0xFAu);
            playing = 1;
            app_say(st == 0xFAu ? "CLOCK IN: START" : "CLOCK IN: CONTINUE", "");
        } else if (st == 0xFCu) {
            idm_stop();
            clockin_stop();
            app_say("CLOCK IN: STOP", "");
        } else if (st == 0xF8u)
            clockin_f8(t, plat_ms(), playing, bar_n, bar_frac);
    }
    clockin_idle(1, plat_ms());
}

static void idm_input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    touch_poll();
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        int w = white_index(k);
        if (!(keys & bit) && (ui.keys & bit)) {
            idm_key_up(k);
            continue;
        }
        if (!(keys & bit) || (ui.keys & bit))
            continue;
        if ((btn & 1u << B_HOME) && w >= 0) {   /* HOME held + white key: that pattern (A1 .. D4), at the bar's end
                                          * (stopped: now); SEL held too: the playing one copied there (as PULSE) */
            char nm[3];
            pat_name(nm, (uint32_t)w);
            if (btn & 1u << B_SEL) {
                uint32_t t;
                if ((uint32_t)w != set.pat)
                    for (t = 0; t < NTRACK; t++)
                        lane_from(&pat[w][t], &set.trk[t]);
                ui.sel_used = 1;
                app_say("COPIED TO", nm);
            } else if (!playing) {
                idm_load_pattern((uint32_t)w, 0u);
                app_say("PATTERN", nm);
            } else {
                pat_next = (int8_t)w;
                app_say("NEXT", nm);
            }
            set_dirty = 1;
            ui.redraw = 1;
            continue;
        }
        if (w >= 0 && pg() == HP_SONG) {   /* SONG: a pattern into the chain */
            uint32_t c = ui.song_cur < NCHAIN ? ui.song_cur : NCHAIN - 1u;
            if ((btn & 1u << B_SEL) && c < set.song_len) {   /* SEL held: in before the cursor's entry */
                chain_insert(c, (uint32_t)w, 1, 0);
                ui.sel_used = 1;
            } else {
                set.chain_pat[c] = (uint8_t)w;
                if (c >= set.song_len) {
                    set.song_len = (uint8_t)(c + 1u);
                    set.chain_rep[c] = 1, set.chain_chord[c] = 0;
                }
            }
            ui.song_cur = (uint8_t)(c + 1u < NCHAIN ? c + 1u : c);
            set_dirty = 1;
            ui.redraw = 1;
            continue;
        }
        if (w < 0) {                     /* black keys: on the mixer, which tracks SHATTER takes */
            static const uint8_t BK[11] = PLAT_BLACK_KEYS;
            uint32_t b;
            for (b = 0; b < NTRACK; b++)
                if (BK[b] == k && pg() == HP_MIXER) {
                    set.trk[b].shin ^= 1u;
                    set_dirty = 1;
                    ui.redraw = 1;
                }
            continue;
        }
        if (ui.ctx == CTX_GLO) {         /* GLO SONGS: white keys 1 2 3 LOAD SAVE CLEAR */
            if (pg() == GP_SONGS && w < 3)
                songs_key((uint32_t)w);
        } else if (pg() == HP_ARRANGE && (btn & 1u << B_SEL)) {   /* ARRANGE: SEL
                                          * + a key, printed into the song, its patterns from that key's on */
            char nm[3];
            pat_name(nm, (uint32_t)w);
            ui.sel_used = 1;
            if (!gc.a_shape)
                app_say("ARRANGE", "IS OFF");
            else {
                arr_print((uint32_t)w);
                app_say("PRINTED FROM", nm);
            }
            ui.redraw = 1;
        } else if (pg() == HP_CHANCE) {   /* CHANCE: a white key rolls */
            idm_roll();
            app_say("ROLLED", CW_NAME[gc.what]);
            ui.redraw = 1;
        } else if (pg() == EP_GEN && (btn & 1u << B_SEL)) {   /* GEN: SEL + a
                                          * pattern key, printed there (as PULSE's) */
            char nm[3];
            pat_name(nm, (uint32_t)w);
            ui.sel_used = 1;
            app_say(gen_print((uint32_t)w) ? "GEN PRINTED TO" : "NO GEN: COPIED TO", nm);
            ui.redraw = 1;
        } else if (pg() == HP_MIXER) {   /* the mixer: white keys mute tracks */
            if (w < NTRACK) {
                set.trk[w].mute ^= 1u;
                if (set.trk[w].mute)
                    trk_release((uint32_t)w);
                set_dirty = 1;
            }
        } else if (pg() == EP_ROLL && !rec_on) {   /* ROLL: a key, that note in the step at the cursor (or out);
                                          * SEL held, the whole chord of it (the track's kind) */
            track_t *tk = &set.trk[set.sel];
            step_t *st = &tk->st[ui.cur];
            if (w < 15) {
                int32_t dg = (w > 13 ? 13 : w) + 7 * ui.koct, sm = deg_semi(dg);
                int was = st->on;
                if (btn & 1u << B_SEL) {
                    step_stamp(set.sel, st, dg, tk->brush, 1);
                    ui.sel_used = 1;
                    sm = st->note[0];
                } else
                    step_toggle(st, sm);
                if (st->on && !was)
                    st->gate = 1, st->vel = 100, st->rat = 1, st->chance = 100, st->slide = 0, st->late = 0;
                ui.roll_pen = (int8_t)sm;
                set_dirty = 1;
                idm_chord_key(k, w, touch_vel(k));
            }
        } else if (w < 14) {
            if (rec_on)                  /* REC: written as it's played */
                rec_press(k, w, touch_vel(k));
            idm_chord_key(k, w, touch_vel(k));
        }
        ui.redraw = 1;
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (k == B_PLAY) {
            if (!playing) {
                song_from = pg() == HP_SONG && ui.song_cur < set.song_len
                                ? ui.song_cur : 0u;   /* (the song from the cursor, on the SONG page) */
                idm_play_from_top();
                playing = 1;
            } else
                idm_stop();
            clockin_stop();
            app_say(playing ? "PLAY" : "STOP", "");
        } else if (k == B_SAVE) {
            if (idm_save_all() == 0) {
                set_dirty = 0;
                app_say("SAVED", "");
            } else
                app_say("SAVE", "FAILED");
        } else if (k == B_GLO) {         /* GLO: the global pages (DEMOS, CPU); again: back */
            if (ui.ctx == CTX_GLO)
                ui.ctx = ui.glo_from;
            else {
                ui.glo_from = ui.ctx;
                ui.ctx = CTX_GLO;
                ui.demo = set.song_at < NENTRY ? set.song_at : (uint8_t)set.scene;
                ui.demo_arm = 0;
                songs_read();
            }
            ui.knob_last = -1;
            ui.redraw = 1;
        } else if (k == B_EDIT || k == B_HOME || k == B_SEQ || k == B_ARP || k == B_ENV || k == B_LFO) {   /* each its
                                          * own pages (as PULSE's); ARP: SEQ's GEN */
            uint32_t c = k == B_HOME ? CTX_HOME : k == B_SEQ || k == B_ARP ? CTX_SEQ : k == B_ENV ? CTX_ENV : k == B_LFO ? CTX_LFO
                                                                                                        : CTX_EDIT;
            if (k == B_ARP)
                go_page(CTX_SEQ, EP_GEN);
            else if (ui.ctx == c && c == CTX_HOME)   /* (HOME again: STRATA) */
                ui.page[c] = 0;
            else if (ui.ctx == c)        /* (again: its next page) */
                ui.page[c] = (uint8_t)((ui.page[c] + 1u) % CTX_N[c]);
            ui.ctx = (uint8_t)c;
            ui.knob_last = -1;
            ui.redraw = 1;
            if (ann_on())
                ann_say(ui.ctx == CTX_HOME ? IDM_ROLE : FAM_NAME[set.trk[set.sel].fam], 0, ANN_NOW);
        } else if (k == B_SEL) {
            ui.sel_used = 0;
        } else if (k == B_FX) {          /* FX: its pages; there, a tap toggles SHATTER; held anywhere, SHATTER only
                                          * while held */
            ui.fx_at = plat_ms();
            if (ui.ctx != CTX_FX) {
                ui.ctx = CTX_FX;
                ui.fx_open = 1;
                ui.fx_mom = 0;
                ui.knob_last = -1;
            } else {
                ui.fx_open = 0;
                ui.fx_mom = !set.sh_on;
                set.sh_on ^= 1u;
                app_say("SHATTER", set.sh_on ? "ON" : "OFF");
            }
        } else if (k == B_REC) {         /* REC: the chord keys write as they're played (an overdub) */
            rec_on ^= 1u;
            app_say("REC", rec_on ? (playing ? "ON: OVERDUB" : "ON: STEP BY STEP") : "OFF");
        } else if ((k == B_OCTDN || k == B_OCTUP) && !(btn & 1u << B_SEL)) {   /* OCT: the keys' octave */
            ui.koct = (int8_t)clamp((int32_t)ui.koct + (k == B_OCTUP ? 1 : -1), -3, 3);
            {
                char o[8];
                o[0] = ui.koct < 0 ? '-' : '+';
                o[1] = (char)('0' + (ui.koct < 0 ? -ui.koct : ui.koct));
                o[2] = 0;
                app_say("OCTAVE", ui.koct ? o : "0");
            }
        } else if (k == B_OCTDN || k == B_OCTUP) {   /* SEL held: UNDO, REDO */
            ui.sel_used = 1;
            if (idm_undo(k == B_OCTUP))
                app_say(k == B_OCTUP ? "REDONE" : "UNDONE", "");
            else
                app_say(k == B_OCTUP ? "NOTHING TO REDO" : "NOTHING TO UNDO", "");
        } else if (k != B_SEL) {
            static const char *const NAME[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE",
                                                 "ARP", "SEQ", "PLAY", "REC", "OCT-", "OCT+"};
            app_say(NAME[k], "COMING");
        }
    }
    if ((e = plat_enc(EN_SELECT)) != 0) {   /* SELECT: the page */
        uint32_t n = CTX_N[ui.ctx];
        ui.page[ui.ctx] = (uint8_t)(((int32_t)ui.page[ui.ctx] + e % (int32_t)n + (int32_t)n) % (int32_t)n);
        ui.knob_last = -1;
        ui.redraw = 1;
        if (ann_on())
            ann_say(PG_NAME[pg()], 0, ANN_NOW);
    }
    if ((e = plat_enc(EN_ALGO)) != 0) {     /* ALGO: the track */
        char t[20];
        set.sel = (uint8_t)(((int32_t)set.sel + e % NTRACK + NTRACK) % NTRACK);
        if (ui.cur >= set.trk[set.sel].len)
            ui.cur = 0;
        ui.knob_last = -1;
        ui.chord_key = 0;
        trk_name(t, set.sel);
        app_say(t, "");
    }
    if ((e = plat_enc(EN_PRESET)) != 0) {   /* PRESET: a sound for the track (SEL held: a family at a time) */
        track_t *tk = &set.trk[set.sel];
        int32_t p = tk->preset != NOPRESET ? (int32_t)tk->preset : (int32_t)(tk->fam * FAMSIZE) - (e > 0 ? 1 : 0);
        if (btn & 1u << B_SEL) {
            int32_t f = p < 0 ? (int32_t)tk->fam : p / (int32_t)FAMSIZE;
            f = ((f + e) % (int32_t)NFAM + (int32_t)NFAM) % (int32_t)NFAM;
            p = f * (int32_t)FAMSIZE;
            ui.sel_used = 1;
        } else
            p = ((p + e) % (int32_t)NPRESET + (int32_t)NPRESET) % (int32_t)NPRESET;
        trk_preset(set.sel, (uint32_t)p);
        set_dirty = 1;
        ui.redraw = 1;
        ui.ov_until = plat_ms() + 1100u;
        if (ann_on())
            ann_say(PRESET[p].name, 0, ANN_NOW);
    }
    for (k = EN_K1; k <= EN_K4; k++)
        if ((e = plat_enc((int)k)) != 0)
            idm_knob(k - EN_K1, e);
    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1;
    ui.keys = keys;
    if ((btn & 1u << B_FX) && ui.fx_open && plat_ms() - ui.fx_at > 400u && !set.sh_on) {
        ui.fx_open = 0;                  /* (held, opening the pages: SHATTER while it's held) */
        ui.fx_mom = 1;
        set.sh_on = 1;
        app_say("SHATTER", "HELD");
    }
    if (!(btn & 1u << B_FX))
        ui.fx_open = 0;
    if (!(btn & 1u << B_FX) && (ui.btn & 1u << B_FX) && ui.fx_mom && plat_ms() - ui.fx_at > 400u) {
        set.sh_on = 0;                   /* (held: let go, it stops) */
        app_say("SHATTER", "OFF");
    }
    if (!(btn & 1u << B_SEL) && (ui.btn & 1u << B_SEL) && !ui.sel_used && pg() == HP_CHANCE) {   /* CHANCE: SEL, the last roll taken back */
        if (roll_ok) {
            uint32_t t;
            for (t = 0; t < NTRACK; t++)
                set.trk[t] = roll_undo[t];
            roll_ok = 0;
            set_dirty = 1;
            app_say("UNDONE", "");
        } else
            app_say("NOTHING TO UNDO", "");
    }
    if (!(btn & 1u << B_SEL) && (ui.btn & 1u << B_SEL) && !ui.sel_used && pg() == HP_ARRANGE && gc.a_shape) {   /* ARRANGE: SEL, a new plan */
        arr_prog[0] = -1;
        rnd_seed ^= plat_ms() * 2654435761u + 1u;
        arr_plan();
        app_say("ARRANGE", "NEW PLAN");
    }
    if (!(btn & 1u << B_SEL) && (ui.btn & 1u << B_SEL) && !ui.sel_used && pg() == EP_GEN) {   /* GEN: SEL, a new register */
        gen_reg[set.sel] = (uint16_t)(rnd_u() | 1u);
        app_say("GEN", "NEW SEED");
    }
    if (!(btn & 1u << B_SEL) && (ui.btn & 1u << B_SEL) && !ui.sel_used && pg() == HP_SONG) {   /* SONG: SEL, song mode on, off */
        set.song_on = (uint8_t)(set.song_len ? !set.song_on : 0u);
        song_started = 0;
        set_dirty = 1;
        app_say("SONG", set.song_on ? "ON" : set.song_len ? "OFF" : "EMPTY");
    }
    if (!(btn & 1u << B_SEL) && (ui.btn & 1u << B_SEL) && !ui.sel_used && (pg() == EP_ROLL || pg() == EP_STEPX)) {
        step_t *st = &set.trk[set.sel].st[ui.cur];   /* SEL (let go, not used for anything else): ROLL, the note at
                                          * the cursor in or out; STEP+, the step cleared */
        if (pg() == EP_ROLL) {
            int was = st->on, in = step_toggle(st, ui.roll_pen);
            if (!was && st->on)
                st->gate = 1, st->vel = 100, st->rat = 1, st->chance = 100, st->slide = 0, st->late = 0;
            app_say("NOTE", in ? "IN" : "OUT");
        } else {
            st->on = 0;
            app_say("STEP", "CLEARED");
        }
        set_dirty = 1;
    }
    ui.btn = btn;
    plat_glow(1);
    {                                    /* LEDs: the mixer's live tracks on the white keys, else the keys held */
        uint32_t lk = keys;
        if (pg() == HP_MIXER) {
            static const uint8_t WK[16] = PLAT_WHITE_KEYS;
            for (k = 0; k < NTRACK; k++)
                if (!set.trk[k].mute)
                    lk |= 1u << WK[k];
        }
        if ((btn & 1u << B_HOME) || (pg() == HP_SONG)) {
            static const uint8_t WK[16] = PLAT_WHITE_KEYS;
            lk = keys | 1u << WK[set.pat];   /* HOME held, SONG: the pattern playing (as PULSE) */
        }
        plat_leds(btn | (set.sh_on ? 1u << B_FX : 0u) | (rec_on && (!playing || (plat_ms() / 250u) & 1u) ? 1u << B_REC : 0u) | (playing ? 1u << B_PLAY : 0u) | (set_dirty ? 1u << B_SAVE : 0u)
                      | (pg() == EP_GEN ? 1u << B_ARP : ui.ctx == CTX_SEQ ? 1u << B_SEQ : ui.ctx == CTX_EDIT ? 1u << B_EDIT : ui.ctx == CTX_ENV ? 1u << B_ENV
                         : ui.ctx == CTX_LFO ? 1u << B_LFO : ui.ctx == CTX_GLO ? 1u << B_GLO : ui.ctx == CTX_FX ? 0u : 1u << B_HOME),
                  lk);
    }
}

void app_input_only(void) { idm_input(); }

/* ================================================================ the screens === */
static int idm_knob_lit(uint32_t i) { return (int32_t)i == ui.knob_last && plat_ms() - ui.knob_at < 600u; }

static uint16_t mix565(uint16_t a, uint16_t b, float t)   /* RGB565, t 0 (a) .. 1 (b) */
{
    int32_t ar = a >> 11, ag = a >> 5 & 63, ab = a & 31, br = b >> 11, bg = b >> 5 & 63, bb = b & 31;
    ar += (int32_t)((float)(br - ar) * t);
    ag += (int32_t)((float)(bg - ag) * t);
    ab += (int32_t)((float)(bb - ab) * t);
    return (uint16_t)(ar << 11 | ag << 5 | ab);
}

static void idm_form(uint32_t t, int32_t cx, int32_t cy, int32_t r, float e);
static void idm_header(const char *left, const char *right_hint, uint32_t pi, uint32_t pn)
{
    char t[8];
    uint32_t i;
    (void)right_hint;
    ui_text(6, 6, 1, left, K_INK);
    for (i = 0; i < pn; i++)             /* the page dots */
        cv_rect(206 - (pn > 9u ? 3 : 4) * (int32_t)pn + (pn > 9u ? 3 : 4) * (int32_t)i, 8, 2, 3, i == pi ? K_INK : K_DIM);
    ui_num(t, (int32_t)(idm_bpm() + 0.5f), 3);
    ui_text_r(234, 6, 1, t, playing ? K_AMBER : K_MID);
    if (ext_bpm > 0.0f)
        ui_text_r(234 - 22, 6, 1, "IN", K_AMBER);
    if (ui.koct) {                       /* the keys' octave, when not 0 */
        char o[4];
        o[0] = ui.koct < 0 ? '-' : '+';
        o[1] = (char)('0' + (ui.koct < 0 ? -ui.koct : ui.koct));
        o[2] = 0;
        ui_text(140, 6, 1, o, K_CYAN);
    }
    {                                    /* the pattern playing, and the one queued: "A1>B2" (as PULSE) */
        char pn[6];
        pat_name(pn, set.pat);
        if (pat_next >= 0) {
            pn[2] = '>';
            pat_name(pn + 3, (uint32_t)pat_next);
        }
        ui_text(104, 6, 1, pn, pat_next >= 0 ? K_AMBER : set.song_on && set.song_len ? K_CYAN : K_MID);
    }
    if (rec_on)                          /* REC: a red dot, beating while it plays */
        ui_disc(160, 9, 3, !playing || (plat_ms() / 250u) & 1u ? K_RED : mix565(K_RED, K_BG, 0.5f));
    if (set.sh_on)                       /* SHATTER on: a shard by the tempo, lit when it strikes */
        cv_rect(234 - (ext_bpm > 0.0f ? 44 : 26), 8, 10, 3, sh.on ? K_INK : K_PINK);
    cv_rect(6, 18, 228, 1, K_DIM);
    if (plat_ms() < ui.msg_until) {      /* a message over the header for a moment */
        cv_rect(0, 0, 240, 18, K_BG);
        ui_text(6, 6, 1, ui.msg[0], K_INK);
        ui_text(6 + ui_text_w(ui.msg[0], 1) + 8, 6, 1, ui.msg[1], K_AMBER);
    }
}

/* four values as gauges along the bottom, K1..K4 lit as they turn */
static void idm_gauges(const char *const *names, const char *const *vals, const float *v, uint16_t col)
{
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        int32_t gx = 30 + 60 * (int32_t)i;
        int lit = idm_knob_lit(i);
        if (!names[i][0])                /* (no knob there) */
            continue;
        ui_gauge(gx, 212, 15, v[i], lit ? K_INK : col, K_DIM);
        ui_text_c(gx, 209, 1, vals[i], lit ? K_AMBER : K_INK);
        ui_text_c(gx, 231, 1, names[i], lit ? K_INK : K_DIM);
    }
}

/* ---- HOME 1: the strata. Each track a layer (T1 at the bottom); time runs right to left past the now line: what's
 * to come on the right, what's played dimmer on the left. Each role draws its own way ---- */
#define ST_TOP 22
#define ST_H 24
#define ST_X0 4
#define ST_X1 200
#define ST_NOW 64
#define ST_PX 5                          /* pixels a 16th */
static uint32_t st_hash(uint32_t a) { a ^= a >> 15; a *= 0x2C1B3C6Du; a ^= a >> 12; a *= 0x297A2D39u; return a ^ a >> 15; }

static int32_t st_y(int32_t y0, int32_t d) { return y0 + ST_H - 3 - clamp(d, 0, 22) * 18 / 22; }

static void st_span(int32_t x0, int32_t x1, int32_t y, int32_t h, uint16_t c)   /* a mark, clipped to the field */
{
    if (x1 <= ST_X0 || x0 >= ST_X1)
        return;
    if (x0 < ST_X0)
        x0 = ST_X0;
    if (x1 > ST_X1)
        x1 = ST_X1;
    cv_rect(x0, y, x1 - x0, h, c);
}

static void st_dotted(int32_t x0, int32_t x1, int32_t y, uint16_t c)
{
    int32_t x;
    for (x = x0 & ~1; x < x1; x += 2)
        if (x >= ST_X0 && x < ST_X1)
            cv_rect(x, y, 1, 1, c);
}

static uint8_t st_raw;                   /* (an echo's mark: its note already the brain's) */
static void st_mark(uint32_t t, int32_t y0, uint32_t at16, const step_t *s, int32_t x0, int32_t x1, uint16_t c)
{
    int32_t nn[4], d;                    /* (as the brain has it: MOVEd up with the chord, FIT to its tones) */
    int8_t sh[5] = {0, 99, 99, 99, 99};
    uint32_t nnum, q;
    if (st_raw) {
        nnum = 1, nn[0] = s->note[0];
    } else
        nnum = step_play(t, s, mut[t][((at16 - pat_at) / RATE16[set.trk[t].rate]) % set.trk[t].len], NOINV, nn);
    d = semi_deg(nn[0], 0);              /* (drawn in degrees: its lowest, the rest above it) */
    for (q = 0; q < nnum && q < 4u; q++)
        sh[q] = (int8_t)clamp(semi_deg(nn[q], 0) - d, 0, 20);
    int32_t i, w = x1 - x0;
    uint32_t f = set.trk[t].fam, sty;    /* how its marks look: by how it plays, then by its sound's family */
    sty = set.trk[t].plays == PL_ARP ? T_ARP : f == F_BASS ? T_BASS : f == F_DRONE ? T_DRONE : f == F_PAD ? T_PAD
        : f == F_TEXTR ? T_TEXTR : trk_poly(t) ? T_CHORD : T_LEAD;
    switch (sty) {
    case T_BASS: {                       /* mass: a block, its height the pitch */
        int32_t h = 3 + clamp(d, 0, 13) * 9 / 13;
        st_span(x0, x1 - 1, y0 + ST_H - 2 - h, h, c);
        break;
    }
    case T_DRONE:                        /* a long bar */
        st_span(x0, x1 - 1, st_y(y0, d + 6), 2, c);
        break;
    case T_CHORD:                        /* stacks: a line a note */
        for (i = 0; i < 4 && sh[i] != 99; i++)
            st_span(x0, x1 - 2, st_y(y0, d + sh[i]), 2, c);
        break;
    case T_PAD:                          /* haze: dotted, long */
        for (i = 0; i < 4 && sh[i] != 99; i++)
            st_dotted(x0, x1 - 1, st_y(y0, d + sh[i]), c);
        break;
    case T_ARP: {                        /* a run: a dash a 16th, climbing */
        uint32_t n = 0, k;
        while (n < 4u && sh[n] != 99)
            n++;
        for (k = 0; (int32_t)k * ST_PX < w; k++)
            st_span(x0 + (int32_t)k * ST_PX, x0 + (int32_t)k * ST_PX + ST_PX - 1,
                    st_y(y0, (d + sh[k % n] + (int32_t)((k / n) & 1u) * 7) / 2 + 2), 1, c);
        break;
    }
    case T_TEXTR: {                      /* scatter */
        uint32_t k;
        for (k = 0; k < (uint32_t)(w / 3 + 2); k++) {
            uint32_t h = st_hash(at16 * 131u + k * 7u + t);
            int32_t x = x0 + (int32_t)(h % (uint32_t)(w > 0 ? w : 1)), y = y0 + 2 + (int32_t)(h >> 8 & 15u);
            if (x >= ST_X0 && x < ST_X1)
                cv_rect(x, y, 1, 1, c);
        }
        break;
    }
    default:                             /* LEAD, GHOST: lines at the pitch */
        st_span(x0, x1 - 2, st_y(y0, d), 2, c);
        break;
    }
}

static void idm_home_strata(void)
{
    float spb = SR * 15.0f / idm_bpm();
    float now = playing && s16 ? (float)(s16 - 1u) + fm_minf(s16_acc / spb, 1.0f) : 0.0f;
    int32_t from = (int32_t)now - (ST_NOW - ST_X0) / ST_PX - 16, to = (int32_t)now + (ST_X1 - ST_NOW) / ST_PX + 1;
    uint32_t i;
    for (i = 0; i < NTRACK; i++) {
        int32_t y0 = ST_TOP + (int32_t)(NTRACK - 1u - i) * ST_H, a;
        const track_t *k = &set.trk[i];
        uint32_t r = RATE16[k->rate];
        uint16_t col = ROLE_COL_OF(i), past = mix565(col, K_BG, 0.55f);
        int sel = i == set.sel;
        cv_rect(ST_X0, y0 + 6, ST_X1 - ST_X0, 1, K_FAINT);   /* the layer's guides */
        cv_rect(ST_X0, y0 + 12, ST_X1 - ST_X0, 1, K_FAINT);
        cv_rect(ST_X0, y0 + 18, ST_X1 - ST_X0, 1, K_FAINT);
        int32_t pa = (int32_t)pat_at;    /* (the steps count from where the pattern came in) */
        for (a = from - ((from - pa) % (int32_t)r + (int32_t)r) % (int32_t)r; a <= to; a += (int32_t)r) {
            const step_t *s;
            int32_t x0, x1;
            uint16_t c;
            if (a < pa)
                continue;
            s = &k->st[((uint32_t)(a - pa) / r) % k->len];
            if (!s->on)
                continue;
            x0 = ST_NOW + (int32_t)(((float)a - now) * (float)ST_PX);
            x1 = x0 + (int32_t)(s->gate * r) * ST_PX;
            c = k->mute || arr_out[i] ? K_DIM : (float)a + (float)(s->gate * r) <= now ? past
                : ((float)a <= now ? (trk_glow[i] > 0.4f ? K_INK : col) : col);
            if ((float)a <= now && (float)a + (float)(s->gate * r) > now && !k->mute) {
                st_mark(i, y0, (uint32_t)a, s, x0, ST_NOW, past);    /* split at the now line */
                st_mark(i, y0, (uint32_t)a, s, ST_NOW, x1, col);
            } else if (s->rat > 1u && k->plays != PL_ARP) {   /* a ratchet: its hits, apart */
                uint32_t h;
                int32_t w = (int32_t)r * ST_PX;
                for (h = 0; h < s->rat; h++)
                    st_mark(i, y0, (uint32_t)a, s, x0 + w * (int32_t)h / (int32_t)s->rat,
                            x0 + w * (int32_t)h / (int32_t)s->rat + (w / (int32_t)s->rat > 3 ? w / (int32_t)s->rat - 1 : 2), c);
            } else
                st_mark(i, y0, (uint32_t)a, s, x0, x1, c);
            {                            /* the tracks that echo it, drawn in their layers */
                uint32_t u;
                for (u = 0; u < NTRACK; u++)
                    if (trk_echo_of(u) == (int)i && !k->mute && !set.trk[u].mute) {
                        step_t g = *s;
                        int32_t gy = ST_TOP + (int32_t)(NTRACK - 1u - u) * ST_H, gn[4];
                        step_play(i, s, 0, NOINV, gn);   /* (from the brain's note, a third up; not moved again) */
                        g.note[0] = (int8_t)clamp(semi_shift(gn[0], 2), -48, 60);
                        g.n = 1;
                        st_raw = 1;
                        st_mark(u, gy, (uint32_t)a, &g, x0 + (int32_t)GHOST_LATE * ST_PX,
                                x0 + (int32_t)(GHOST_LATE + 2u) * ST_PX,
                                (float)a + (float)GHOST_LATE + 2.0f <= now ? mix565(ROLE_COL_OF(u), K_BG, 0.55f)
                                                                           : ROLE_COL_OF(u));
                        st_raw = 0;
                    }
            }
        }
        cv_rect(ST_X1, y0, 240 - ST_X1, ST_H, K_BG);
        ui_text(ST_X1 + 6, y0 + 9, 1, FAM_NAME[set.trk[i].fam], sel ? K_INK : k->mute || arr_out[i] ? K_FAINT : K_DIM);
        if (sel)
            cv_rect(ST_X1 + 2, y0 + 9, 2, 7, ROLE_COL_OF(i));
    }
    cv_rect(ST_NOW, ST_TOP - 2, 1, NTRACK * ST_H + 2, K_INK);
}

/* ---- HOME 2: the key: the scale on a keyboard, its seven chords under the keys that play them ---- */
static int chord_minor(uint32_t d)       /* the scale's chord on degree d: its third minor */
{
    const uint8_t *sc = SCALE[set.scale];
    return (sc[(d + 2u) % 7u] + 12 - sc[d]) % 12 == 3;
}

static void idm_home_key(void)
{
    static const char *const RN[7] = {"i", "ii", "iii", "iv", "v", "vi", "vii"};
    const uint8_t *sc = SCALE[set.scale];
    uint32_t i, used = 0;
    const track_t *k = &set.trk[set.sel];
    uint16_t col = ROLE_COL_OF(set.sel);
    int32_t x;
    char a[8], b[8], c[8], d[8];
    const char *names[4] = {"KEY", "SCALE", "TEMPO", "LOCK"}, *vals[4] = {a, b, c, d};
    float v[4];
    x = ui_text(10, 30, 3, NOTE_NAME[set.key], K_INK);
    ui_text(x + 14, 30, 3, SCALE_NAME[set.scale], K_AMBER);
    for (i = 0; i < 12u; i++) {          /* the keyboard: the scale's notes lit, the root in the track's colour */
        uint32_t pc = (i + 12u - set.key) % 12u, j, in = 0;
        int32_t px = 6 + 19 * (int32_t)i;
        for (j = 0; j < 7u; j++)
            in |= sc[j] == pc;
        if (pc == 0u)
            cv_rect(px, 62, 16, 22, col);
        else if (in)
            cv_rect(px, 62, 16, 22, K_DIM);
        else {
            cv_rect(px, 62, 16, 1, K_DIM);
            cv_rect(px, 83, 16, 1, K_DIM);
            cv_rect(px, 62, 1, 22, K_DIM);
            cv_rect(px + 15, 62, 1, 22, K_DIM);
        }
        ui_text_c(px + 8, 89, 1, NOTE_NAME[i], in ? K_INK : K_DIM);
    }
    ui_text(6, 108, 1, "KEYS 1-7 PLAY THE CHORDS", K_MID);
    for (i = 0; i < NSTEP; i++)          /* the degrees the track's pattern uses */
        if (k->st[i].on && i < k->len)
            used |= 1u << (((semi_deg(k->st[i].note[0], 0) % 7) + 7) % 7);
    for (i = 0; i < 7u; i++) {
        int32_t bx = 6 + 33 * (int32_t)i;
        char rn[6];
        uint32_t j;
        int on = ui.chord_key && (ui.chord_key - 1u) % 7u == i;
        uint16_t bc = on ? K_INK : used >> i & 1u ? col : K_DIM;
        for (j = 0; RN[i][j]; j++)
            rn[j] = chord_minor(i) ? RN[i][j] : (char)(RN[i][j] - 32);
        rn[j] = 0;
        if (on)
            cv_rect(bx, 120, 30, 26, mix565(col, K_BG, 0.6f));
        cv_rect(bx, 120, 30, 1, bc);
        cv_rect(bx, 145, 30, 1, bc);
        cv_rect(bx, 120, 1, 26, bc);
        cv_rect(bx + 29, 120, 1, 26, bc);
        ui_textm(bx + 15 - ui_text_w(rn, 1) / 2, 130, 1, rn, K_INK);
        a[0] = (char)('1' + i);
        a[1] = 0;
        ui_text_c(bx + 15, 152, 1, a, K_DIM);
    }
    {
        char t[20];
        trk_name(t, set.sel);
        ui_text(6, 170, 1, t, col);
        ui_text(6 + ui_text_w(t, 1) + 8, 170, 1, trk_poly(set.sel) ? COLOUR_NAME[k->brush] : "NOTES", K_MID);
    }
    sc_cpy(a, NOTE_NAME[set.key]);
    sc_cpy(b, SCALE_ABBR[set.scale]);
    ui_num(c, set.bpm, 3);
    sc_cpy(d, set.lock ? "ON" : "OFF");   /* (LOCK: the roll's notes kept to the scale) */
    v[0] = (float)set.key / 11.0f;
    v[1] = (float)set.scale / (float)(NSCALE - 1);
    v[2] = ((float)set.bpm - 40.0f) / 160.0f;
    v[3] = set.lock ? 1.0f : 0.0f;
    idm_gauges(names, vals, v, col);
}

/* ---- HOME 3: the brain: the chord all follow, the seven it can be, and how each track follows ---- */
static void idm_home_brain(void)
{
    static const char *const RN[7] = {"i", "ii", "iii", "iv", "v", "vi", "vii"};
    uint32_t i, j, same = 1;
    int32_t d = br_deg, x;
    int lt = set.lead >= LD_TRACK ? (int)set.lead - LD_TRACK : -1;
    uint16_t lc = lt >= 0 ? ROLE_COL_OF((uint32_t)lt) : K_AMBER;
    char a[12], b[8], c[8], e[8], rn[6], t[24];
    const char *names[4] = {"LEADS", "FOLLOWS", "CHORD", "ALL"}, *vals[4] = {a, b, c, e};
    float v[4];
    if (set.lead == LD_OFF) {
        ui_text(10, 30, 3, "OFF", K_DIM);
        ui_text(10, 58, 1, "EVERY TRACK AS WRITTEN", K_MID);
    } else if (d < 0) {
        ui_text(10, 30, 3, "-", K_DIM);
        ui_text(10, 58, 1, set.lead == LD_KEYS ? "PLAY A CHORD ON THE KEYS" : "WAITING FOR ITS FIRST CHORD", K_MID);
    } else {
        for (j = 0; RN[d][j]; j++)
            rn[j] = chord_minor((uint32_t)d) ? RN[d][j] : (char)(RN[d][j] - 32);
        rn[j] = 0;
        x = ui_textm(10, 28, 4, rn, lc);
        sc_cpy(t, NOTE_NAME[(set.key + SCALE[set.scale][d]) % 12u]);
        sc_cat(t, " ");
        sc_cat(t, br_col == 1u ? (chord_minor((uint32_t)d) ? "MIN" : "MAJ") : COLOUR_NAME[br_col]);
        ui_text(x + 12, 30, 2, t, K_INK);
        ui_text(x + 12, 50, 1, set.lead == LD_KEYS ? "FROM THE KEYS" : "FROM ITS STEPS", K_MID);
    }
    for (i = 0; i < 7u; i++) {           /* the seven, the chord lit */
        int32_t bx = 6 + 33 * (int32_t)i;
        int on = (int32_t)i == d && set.lead;
        for (j = 0; RN[i][j]; j++)
            rn[j] = chord_minor(i) ? RN[i][j] : (char)(RN[i][j] - 32);
        rn[j] = 0;
        cv_rect(bx, 70, 30, 18, on ? mix565(lc, K_BG, 0.45f) : K_FAINT);
        ui_textm(bx + 15 - ui_text_w(rn, 1) / 2, 76, 1, rn, on ? K_INK : K_MID);
    }
    for (i = 0; i < NTRACK; i++) {       /* each track: how it follows; the dot lit when its last note is the chord's */
        const track_t *k = &set.trk[i];
        int32_t y = 98 + 12 * (int32_t)i, ld = trk_last_deg[i];
        int lead = (int)i == lt, tone = 0;
        uint16_t tc = ROLE_COL_OF(i);
        if (i == set.sel)
            cv_rect(4, y - 2, 232, 11, mix565(tc, K_BG, 0.8f));
        cv_rect(6, y - 1, 3, 9, tc);
        trk_name(t, i);
        ui_text(14, y, 1, t, k->mute ? K_DIM : K_INK);
        ui_text_r(214, y, 1, lead ? "LEADS" : !set.lead ? "-" : FOLLOW_NAME[k->follow],
                  lead ? lc : k->follow && set.lead ? K_INK : K_DIM);
        if (set.lead && d >= 0 && !lead && k->follow) {
            const int8_t *sh = COLOUR[br_col];
            for (j = 0; j < 4u && sh[j] != 99; j++)
                tone |= (((int32_t)ld - d - sh[j]) % 7 + 7) % 7 == 0;
            ui_disc(226, y + 3, 2, tone ? tc : K_DIM);
        }
        if (set.trk[i].follow != set.trk[0].follow)
            same = 0;
    }
    if (lt >= 0) {
        a[0] = 'T', a[1] = (char)('1' + lt), a[2] = 0;
    } else
        sc_cpy(a, set.lead == LD_KEYS ? "KEYS" : "OFF");
    sc_cpy(b, FOLLOW_NAME[set.trk[set.sel].follow]);
    sc_cpy(c, d < 0 ? "-" : RN[d]);
    if (d >= 0 && !chord_minor((uint32_t)d))
        for (j = 0; c[j]; j++)
            c[j] = (char)(c[j] - 32);
    sc_cpy(e, same ? FOLLOW_NAME[set.trk[0].follow] : "MIX");
    v[0] = (float)set.lead / (float)(NLEAD - 1);
    v[1] = (float)set.trk[set.sel].follow / (float)(NFOLLOW - 1);
    v[2] = (float)(d + 1) / 7.0f;
    v[3] = same ? (float)set.trk[0].follow / (float)(NFOLLOW - 1) : 0.5f;
    idm_gauges(names, vals, v, lc);
}

/* ---- HOME 6: CHANCE (as PULSE's): what a key will roll, as a sentence ---- */
static void idm_home_chance(void)
{
    static const char *const NAMES[4] = {"DEPTH", "WHAT", "WHO", "DRIFT"};
    char a[8], d[8], who[24];
    const char *vals[4];
    uint32_t i;
    ui_num(a, gc.depth * 100u / 127u, 1);
    sc_cat(a, "%");
    ui_num(d, gc.drift * 100u / 127u, 1);
    sc_cat(d, "%");
    vals[0] = a, vals[1] = CW_NAME[gc.what], vals[2] = CO_NAME[gc.who], vals[3] = d;
    for (i = 0; i < 4u; i++) {
        int32_t x = 8 + 58 * (int32_t)i;
        ui_text(x, 28, 1, NAMES[i], idm_knob_lit(i) ? K_INK : K_MID);
        ui_text(x, 40, 1, vals[i], idm_knob_lit(i) ? K_AMBER : K_INK);
    }
    cv_rect(8, 54, 224, 1, K_FAINT);
    ui_text(8, 68, 2, "A KEY ROLLS", K_INK);
    ui_text(8, 92, 2, gc.what == CW_ALL ? "EVERYTHING" : gc.what == CW_SOUND ? "THE SOUND" : gc.what == CW_NOTES ? "THE NOTES" : "THE STEPS",
            K_AMBER);
    if (gc.who == CO_ALL)
        ui_text(8, 116, 2, "OF ALL 8", K_INK);
    else if (gc.who == CO_GROUP) {
        uint32_t g = set.sel / 4u;
        sc_cpy(who, "OF T1-T4");
        who[4] = (char)('1' + 4u * g), who[7] = (char)('4' + 4u * g);
        ui_text(8, 116, 2, who, K_INK);
    } else {
        trk_name(who, set.sel);
        ui_text(8, 116, 2, "OF", K_INK);
        ui_text(44, 116, 2, who, ROLE_COL_OF(set.sel));
    }
    ui_text(8, 140, 2, "BY", K_INK);
    ui_text(44, 140, 2, a, K_AMBER);
    ui_text(8, 172, 1, gc.drift ? "DRIFT: SOUNDS WANDER EACH BAR" : "DRIFT OFF: SOUNDS STAY PUT", gc.drift ? K_INK : K_DIM);
    ui_text(8, 196, 1, "SEL UNDOES THE LAST ROLL", roll_ok ? K_INK : K_DIM);
}

/* ---- EDIT 9: GEN (as PULSE's): the register (the bit coming round marked), the value at each step as it last
 * passed (lit where it played), what it drives ---- */
static void idm_edit_gen(void)
{
    const gen_t *g = &gc.g[set.sel];
    const track_t *k = &set.trk[set.sel];
    uint32_t rl = g->len, r = gen_reg[set.sel], i, n = k->len;
    uint16_t col = ROLE_COL_OF(set.sel), on = g->dest ? col : K_DIM;
    const char *how = g->lock >= 120u ? "LOOPS" : g->lock <= 8u ? "NEW EACH TIME" : "SLIPS";
    char a[4][12], t[32];
    const char *names[4] = {"LOCK", "LENGTH", "DEST", "RANGE"}, *vals[4] = {a[0], a[1], a[2], a[3]};
    float v[4];
    int32_t cw = 224 / (int32_t)rl, lp = playing && s16 > pat_at ? (int32_t)(((s16 - 1u - pat_at) / RATE16[k->rate]) % n) : -1;
    trk_name(t, set.sel);
    ui_text(8, 26, 1, t, col);
    if (g->dest == GD_MOTIF) {           /* MOTIF: the theme (dim) and the variation playing (lit), as notes */
        const motif_t *m = &mo[set.sel];
        uint32_t home = m->cyc % g->len;
        names[1] = "RETURN";
        t[0] = 0;
        if (!m->tr && !m->rot && !m->rev && !m->inv && !m->frag && !m->orn)
            sc_cpy(t, "THEME");
        else {
            if (m->tr) {
                char nn[4];
                sc_cat(t, m->tr > 0 ? "UP " : "DOWN ");
                ui_num(nn, (uint32_t)(m->tr > 0 ? m->tr : -m->tr), 1);
                sc_cat(t, nn);
                sc_cat(t, " ");
            }
            if (m->inv)
                sc_cat(t, "INV ");
            if (m->rev)
                sc_cat(t, "REV ");
            if (m->rot)
                sc_cat(t, "SHIFT ");
            if (m->frag)
                sc_cat(t, "HALF ");
            if (m->orn)
                sc_cat(t, "PASS");
        }
        ui_text_r(232, 26, 1, t, K_AMBER);
        for (i = 0; i < n; i++) {        /* a column a step: the theme's note, the variation's */
            int32_t x = 8 + (int32_t)i * 14, d, dv;
            uint32_t src;
            int32_t doff, inv;
            float vm;
            if (k->st[i].on) {
                d = clamp(semi_deg(k->st[i].note[0], 0), -7, 20);
                cv_rect(x, 128 - (d + 7) * 3, 12, 2, K_DIM);
            }
            if (gen_map(set.sel, i, &src, &doff, &inv, &vm)) {
                step_t vs = k->st[src];
                step_xform(&vs, doff, inv);
                dv = clamp(semi_deg(vs.note[0], 0), -7, 20);
                cv_rect(x + 2, 127 - (dv + 7) * 3, 8, 4, vm < 1.0f ? mix565(col, K_BG, 0.45f) : col);
            }
            if ((int32_t)i == lp)
                cv_rect(x, 134, 12, 2, K_INK);
        }
        ui_num(a[1], g->len, 2);
        ui_num(t, home + 1u, 1);
        sc_cat(t, " OF ");
        ui_num(t + sc_len(t), g->len, 1);
        ui_text_c(120, 150, 1, t, K_MID);
        ui_text_c(120, 166, 1, "THE THEME COMES BACK EVERY RETURN TIMES", K_FAINT);
    } else if (g->dest == GD_CELLS) {    /* CELLS: the grid, a row a track on CELLS, the playhead down it */
        uint32_t tr, nr = 0, row = 0;
        int32_t rh;
        names[1] = "RESTART";
        names[3] = "RULE";
        for (tr = 0; tr < NTRACK; tr++)
            nr += gc.g[tr].dest == GD_CELLS;
        rh = nr ? clamp(96 / (int32_t)nr, 6, 24) : 24;
        ui_text_r(232, 26, 1, cell_rule(set.sel)->name, K_AMBER);
        for (tr = 0; tr < NTRACK; tr++) {
            int32_t y = 40 + (int32_t)row * rh;
            if (gc.g[tr].dest != GD_CELLS)
                continue;
            for (i = 0; i < set.trk[tr].len; i++) {
                int alive = cells[tr] >> i & 1u, wr = set.trk[tr].st[i].on;
                cv_rect(8 + (int32_t)i * 14, y, 12, rh - 2,
                        alive ? (wr ? ROLE_COL_OF(tr) : mix565(ROLE_COL_OF(tr), K_INK, 0.5f)) : K_FAINT);
            }
            if (tr == set.sel)
                cv_rect(4, y, 2, rh - 2, K_INK);
            row++;
        }
        if (lp >= 0)
            cv_rect(8 + lp * 14, 40 + (int32_t)nr * rh, 12, 2, K_INK);
        ui_num(t, cell_gen[set.sel] + 1u, 1);
        sc_cat(t, " OF ");
        ui_num(t + sc_len(t), g->len, 1);
        ui_text_c(120, 150, 1, t, K_MID);
        ui_text_c(120, 166, 1, "LIGHT: BORN WHERE NOTHING'S WRITTEN", K_FAINT);
        ui_num(a[1], g->len, 2);
    } else {
        ui_text_r(232, 26, 1, how, on);
        for (i = 0; i < rl; i++) {       /* the register: oldest left, the bit coming round underlined */
            int32_t x = 8 + (int32_t)i * cw;
            uint32_t bit = r >> (rl - 1u - i) & 1u;
            cv_rect(x + 1, 40, cw - 2, 14, bit ? on : K_FAINT);
            if (i == 0u)
                cv_rect(x + 1, 56, cw - 2, 2, K_AMBER);
        }
        for (i = 0; i < n; i++) {        /* the value at each step, last time round */
            int32_t x = 8 + (int32_t)i * 14, h = 4 + (int32_t)gen_v[set.sel][i] * 60 / 255;
            int lit = g->dest == GD_STEPS ? (int)(gen_play[set.sel] >> i & 1u) : g->dest != GD_OFF && k->st[i].on;
            cv_rect(x, 132 - h, 12, h, lit ? col : K_FAINT);
            if ((int32_t)i == lp)
                cv_rect(x, 134, 12, 2, K_INK);
        }
        if (g->dest) {
            sc_cpy(t, "> ");
            sc_cat(t, GD_NAME[g->dest]);
            ui_text_c(120, 150, 2, t, K_INK);
        } else
            ui_text_c(120, 154, 1, "DEST: TURN K3", K_DIM);
        ui_num(a[1], g->len, 2);
    }
    ui_text_c(120, 182, 1, "SEL NEW SEED   SEL+KEY PRINT", K_FAINT);
    ui_num(a[0], g->lock, 3);
    sc_cpy(a[2], GD_NAME[g->dest]);
    if (g->dest == GD_CELLS) {
        sc_cpy(a[3], cell_rule(set.sel)->name);
        a[3][5] = 0;                     /* (five letters fit the gauge) */
    } else
        ui_num(a[3], g->range, 3);
    v[0] = (float)g->lock / 127.0f;
    v[1] = (float)(g->len - 2u) / 14.0f;
    v[2] = (float)g->dest / (float)(NGD - 1);
    v[3] = (float)g->range / 127.0f;
    idm_gauges(names, vals, v, col);
}

/* ---- HOME 8: SONG (as PULSE's): the sixteen patterns, and the chain that plays them in order ---- */
static void song_chord(char *b, uint32_t c)   /* an entry's chord: "iv", "V" ("": none) */
{
    static const char *const RN[8] = {"", "i", "ii", "iii", "iv", "v", "vi", "vii"};
    uint32_t j;
    for (j = 0; RN[c][j]; j++)
        b[j] = c && !chord_minor(c - 1u) ? (char)(RN[c][j] - 32) : RN[c][j];
    b[j] = 0;
}

static void idm_home_song(void)
{
    uint32_t i, t, selh = plat_buttons() >> B_SEL & 1u;
    char a[6], b[6], c[6], d[6];
    const char *names[4] = {"CURSOR", "PATTERN", selh ? "CHORD" : "REPEATS", "LENGTH"}, *vals[4] = {a, b, c, d};
    float v[4];
    for (i = 0; i < NPAT; i++) {         /* the grid: A..D down, 1..4 across; each track with steps, its colour */
        int32_t x = 10 + 56 * (int32_t)(i % 4u), y = 26 + 22 * (int32_t)(i / 4u);
        char nm[3];
        int now = i == set.pat, next = pat_next == (int8_t)i;
        pat_name(nm, i);
        cv_rect(x, y, 50, 18, now ? K_CYAN_DIM : K_FAINT);
        if (next)
            ui_brackets(x - 1, y - 1, 52, 20, 4, K_AMBER);
        ui_text(x + 4, y + 6, 1, nm, now ? K_INK : K_MID);
        for (t = 0; t < NTRACK; t++) {
            uint32_t j, on = 0;
            for (j = 0; j < NSTEP && !on; j++)
                on = now ? set.trk[t].st[j].on : pat[i][t].st[j].on;
            cv_rect(x + 20 + 3 * (int32_t)t, y + 5, 2, 8, on ? ROLE_COL_OF(t) : K_DIM);
        }
    }
    cv_rect(8, 118, 224, 1, K_FAINT);
    ui_text(8, 124, 1, "CHAIN", K_MID);
    ui_text_r(232, 124, 1, set.song_on ? "SONG ON" : "SONG OFF: SEL", set.song_on ? K_AMBER : K_DIM);
    ui_text(44, 124, 1, selh ? "KEY INS  K4 +/-" : "KEY WRITES", K_DIM);
    {                                    /* the chain: entries in a row, scrolled to the cursor (playing: the song) */
        int follow = set.song_on && playing && plat_ms() - ui.knob_at > 2000u;
        uint32_t at = follow ? song_pos : ui.song_cur;
        int32_t first = at > 3u ? (int32_t)at - 3 : 0, j;
        for (j = 0; j < 6; j++) {
            int32_t e = first + j, x = 8 + 38 * j;
            if (e > (int32_t)set.song_len || e >= NCHAIN)
                break;
            if (e == (int32_t)set.song_len)   /* past the end: where a key adds */
                ui_text(x + 6, 144, 1, "+", e == (int32_t)ui.song_cur ? K_INK : K_DIM);
            else {
                char nm[3], r[4] = {'X', 0, 0, 0}, ch[6];
                int on = set.song_on && playing && song_started && e == (int32_t)song_pos;
                pat_name(nm, set.chain_pat[e]);
                ui_text(x + 4, 140, 2, nm, on ? K_AMBER : K_INK);
                ui_num(r + 1, set.chain_rep[e], 1);
                ui_text(x + 6, 158, 1, r, K_MID);
                if (set.chain_chord[e]) {   /* its chord for the brain, below */
                    song_chord(ch, set.chain_chord[e]);
                    ui_textm(x + 17 - ui_text_w(ch, 1) / 2, 176, 1, ch, K_AMBER);
                }
                if (on)                  /* how far through its repeats */
                    cv_rect(x + 2, 168, (30 * ((int32_t)song_rep + 1)) / (int32_t)set.chain_rep[e], 2, K_AMBER);
            }
            if (e == (int32_t)ui.song_cur)
                ui_brackets(x, 136, 34, 36, 4, K_CYAN);
        }
    }
    ui_num(a, ui.song_cur + 1u, 2);
    if (ui.song_cur < set.song_len) {
        pat_name(b, set.chain_pat[ui.song_cur]);
        if (selh) {
            song_chord(c, set.chain_chord[ui.song_cur]);
            if (!c[0])
                c[0] = '-', c[1] = 0;
        } else {
            c[0] = 'X';
            ui_num(c + 1, set.chain_rep[ui.song_cur], 1);
        }
    } else {
        b[0] = '-', b[1] = 0;
        c[0] = '-', c[1] = 0;
    }
    ui_num(d, set.song_len, 2);
    v[0] = set.song_len ? (float)ui.song_cur / (float)set.song_len : 0.0f;
    v[1] = ui.song_cur < set.song_len ? (float)set.chain_pat[ui.song_cur] / 15.0f : 0.0f;
    v[2] = ui.song_cur >= set.song_len ? 0.0f
           : selh ? (float)set.chain_chord[ui.song_cur] / 7.0f : (float)(set.chain_rep[ui.song_cur] - 1u) / 15.0f;
    v[3] = (float)set.song_len / (float)NCHAIN;
    idm_gauges(names, vals, v, K_CYAN);
}

/* ---- EDIT 9: NOTE: each note's own: its pitch swooping home (a comet from above, a rise from below), SPRAY (its
 * brightness, colour and length, a little different each time), WIDTH (somewhere else across the stereo) ---- */
static void aa_line(float x0, float y0, float x1, float y1, uint16_t c, float a);
static void idm_edit_note(int spray)   /* ENV PITCH (each note swooping home), LFO SPRAY (each note its own) */
{
    uint32_t t = set.sel, i;
    uint16_t col = ROLE_COL_OF(t);
    float amt = (float)gc.p_amt[t], tm = (float)gc.p_time[t] / 127.0f, sp = (float)gc.spray[t] / 127.0f;
    char a[8], b[8], c[8], d[8];
    const char *names[4] = {"PITCH", "SWOOP", "", ""}, *vals[4] = {a, b, c, d};
    float v[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    int32_t px = 8, py = 110;
    if (!spray) {
        ui_text(8, 26, 1, "EACH NOTE'S PITCH, ARRIVING", K_MID);
        ui_text_r(232, 26, 1, amt > 0.0f ? "FROM ABOVE" : amt < 0.0f ? "FROM BELOW" : "STRAIGHT", amt != 0.0f ? K_AMBER : K_DIM);
        cv_rect(8, 110, 224, 1, K_FAINT);   /* the note's pitch over time: where it starts, home at the line */
        for (i = 0; i <= 112u; i++) {
            float x = (float)i / 112.0f, k = 1.0f / (0.02f + tm * tm * 1.5f), y = amt * fm_exp2f(-x * k * 1.44f);
            int32_t X = 8 + (int32_t)i * 2, Y = 110 - (int32_t)((y < 0.0f ? -1.0f : 1.0f) * fm_sqrtf(fm_fabsf(y) / 48.0f) * 64.0f);   /* (a semitone still shows) */
            if (i)
                aa_line((float)px, (float)py, (float)X, (float)Y, col, 1.0f);
            px = X, py = Y;
        }
        ui_text_c(120, 184, 1, "PITCH: HOW FAR  SWOOP: HOW LONG", K_DIM);
        if (gc.p_amt[t] > 0) {
            a[0] = '+';
            ui_num(a + 1, (uint32_t)gc.p_amt[t], 1);
        } else if (gc.p_amt[t] < 0) {
            a[0] = '-';
            ui_num(a + 1, (uint32_t)-gc.p_amt[t], 1);
        } else
            sc_cpy(a, "0");
        ui_num(b, gc.p_time[t], 3);
        c[0] = d[0] = 0;
        v[0] = ((float)gc.p_amt[t] + 48.0f) / 96.0f;
        v[1] = tm;
        idm_gauges(names, vals, v, col);
        return;
    }
    ui_text(8, 26, 1, "EACH NOTE A LITTLE DIFFERENT", K_MID);
    for (i = 0; i < 16u; i++) {          /* SPRAY: sixteen notes, as they might come (their brightness, their length; WIDTH
                                          * where they sit) */
        uint32_t hsh = wt_hash(i * 2654435761u + 7u);
        float r1 = (float)(hsh & 255u) / 255.0f - 0.5f, r3 = (float)(hsh >> 8 & 255u) / 255.0f - 0.5f,
              r4 = (float)(hsh >> 16 & 255u) / 255.0f - 0.5f;
        int32_t x = 8 + (int32_t)i * 14, h = 16 + (int32_t)(40.0f * (1.0f + r1 * sp * 1.6f)), w = 4 + (int32_t)(6.0f * (1.0f + r3 * sp * 1.4f));
        cv_rect(x, 140 - h, w > 12 ? 12 : w, h, mix565(col, K_INK, fm_clampf(0.5f + r1 * sp, 0.0f, 1.0f) * 0.6f));
        cv_rect(120 + (int32_t)(r4 * 2.0f * 110.0f * (float)gc.width[t] / 127.0f) - 1, 160, 3, 6, col);
    }
    cv_rect(8, 163, 224, 1, K_FAINT);
    ui_text_c(120, 184, 1, sp > 0.0f ? "SPRAY: EACH ITS OWN  WIDTH: EACH ITS PLACE" : "EVERY NOTE THE SAME", sp > 0.0f ? K_MID : K_DIM);
    names[0] = "SPRAY", names[1] = "WIDTH";
    ui_num(a, gc.spray[t], 3);
    ui_num(b, gc.width[t], 3);
    c[0] = d[0] = 0;
    v[0] = sp;
    v[1] = (float)gc.width[t] / 127.0f;
    idm_gauges(names, vals, v, col);
}

/* ---- HOME 6: BREAKS: GAPS (bars ending in silence) and FREEZE (SHATTER holding a grain) ---- */
static void idm_home_breaks(void)
{
    static const char *const LEN_NAME[4] = {"8TH", "BEAT", "HALF", "BAR"};
    char a[8], b[8], c[8], d[8];
    const char *names[4] = {"GAPS", "LENGTH", "KEEP", "FREEZE"}, *vals[4] = {a, b, c, d};
    float v[4];
    uint32_t i, bar16 = playing ? (s16 + 15u) % 16u : 99u;
    for (i = 0; i < 16u; i++) {          /* a bar: where a gap could fall (the longest), this bar's lit */
        int32_t x = 8 + (int32_t)i * 14;
        int could = i >= 16u - (2u << gc.gap_len) && gc.gaps, now = i >= gap_from && playing;
        cv_rect(x, 40, 12, 30, now ? K_INK : could ? mix565(K_AMBER, K_BG, 0.55f) : K_FAINT);
        if (i == bar16)
            cv_rect(x, 72, 12, 2, K_AMBER);
    }
    ui_text(8, 84, 1, gc.gaps ? "A BAR NOW AND THEN ENDS IN SILENCE" : "GAPS OFF", gc.gaps ? K_INK : K_DIM);
    ui_text(8, 98, 1, gc.gap_keep == GK_TAILS ? "ONLY THE ECHOES RING ON" : gc.gap_keep == GK_BASS ? "THE BASS PLAYS ON" : "ONE TRACK PLAYS ON",
            gc.gaps ? K_MID : K_DIM);
    cv_rect(8, 116, 224, 1, K_FAINT);
    ui_text(8, 126, 1, "FREEZE", gc.freeze ? K_PINK : K_DIM);
    ui_text(8, 140, 1, gc.freeze ? "SHATTER NOW AND THEN HOLDS A GRAIN" : "FREEZE OFF", gc.freeze ? K_INK : K_DIM);
    ui_text(8, 154, 1, set.sh_on ? "SHATTER IS ON" : "SHATTER IS OFF: TAP FX HERE", set.sh_on ? K_PINK : K_DIM);
    if (sh.on && sh.mode == SHM_FREEZE)
        cv_rect(8, 168, 224, 6, K_PINK);
    ui_num(a, gc.gaps, 3);
    sc_cpy(b, LEN_NAME[gc.gap_len]);
    sc_cpy(c, GK_NAME[gc.gap_keep]);
    ui_num(d, gc.freeze, 3);
    v[0] = (float)gc.gaps / 127.0f;
    v[1] = (float)gc.gap_len / 3.0f;
    v[2] = (float)gc.gap_keep / (float)(NGK - 1);
    v[3] = (float)gc.freeze / 127.0f;
    idm_gauges(names, vals, v, K_PINK);
}

/* ---- HOME 7: ARRANGE: the energy curve, phrase by phrase; under it, each track in or out (the arrangement, as a
 * timeline); the chords and the patterns ---- */
static void idm_home_arrange(void)
{
    static const char *const LEN_NAME[4] = {"8", "16", "32", "64"};
    char a[8], b[8], c[8], d[8], t[8];
    const char *names[4] = {"SHAPE", "LENGTH", "HARMONY", "PATTERNS"}, *vals[4] = {a, b, c, d};
    float v[4];
    uint32_t ph, tr, pb = arr_phrase_bars(), bar = playing && gc.a_shape ? (arr_bar + arr_bars() - 1u) % arr_bars() : 0u,
             now = bar / pb;
    if (!gc.a_shape) {
        ui_text_c(120, 70, 2, "ARRANGE OFF", K_DIM);
        ui_text_c(120, 100, 1, "K1: A SHAPE, AND THE TRACKS COME AND GO", K_MID);
        ui_text_c(120, 116, 1, "WITH IT, THE SPARSEST FIRST", K_MID);
    } else {
        for (ph = 0; ph < NPHRASE; ph++) {   /* the curve */
            int32_t x = 8 + 28 * (int32_t)ph, h = 4 + (int32_t)(arr_ev[ph] * 48.0f);
            int cur = playing && ph == now;
            uint32_t m = arr_mask(arr_pp[ph], arr_ev[ph]);
            int32_t ch = arr_chord(ph);
            cv_rect(x, 86 - h, 26, h, cur ? mix565(K_AMBER, K_BG, 0.3f) : K_FAINT);
            if (cur)                     /* how far through the phrase */
                cv_rect(x, 88, 2 + 24 * (int32_t)(bar % pb + 1u) / (int32_t)pb, 2, K_AMBER);
            for (tr = 0; tr < NTRACK; tr++)   /* the tracks in */
                cv_rect(x, 96 + 8 * (int32_t)tr, 26, 6,
                        m >> tr & 1u ? (cur ? ROLE_COL_OF(tr) : mix565(ROLE_COL_OF(tr), K_BG, 0.35f)) : K_FAINT);
            if (ch >= 0) {
                song_chord(t, (uint32_t)ch + 1u);
                ui_textm(x + 13 - ui_text_w(t, 1) / 2, 166, 1, t, cur ? K_AMBER : K_MID);
            }
            if (ph == 0u || arr_pp[ph] != arr_pp[ph - 1u]) {   /* the pattern, where it changes */
                pat_name(t, arr_pp[ph]);
                ui_text(x + 2, 180, 1, t, K_DIM);
            }
        }
        if (!set.lead && gc.a_harm)
            ui_text_r(232, 26, 1, "BRAIN OFF: NO CHORDS", K_DIM);
        else
            ui_text(8, 26, 1, set.song_on && gc.a_pats ? "SONG ON: ITS PATTERNS" : "SEL NEW PLAN  SEL+KEY PRINT", K_FAINT);
    }
    sc_cpy(a, AS_NAME[gc.a_shape]);
    sc_cpy(b, LEN_NAME[gc.a_len]);
    ui_num(c, gc.a_harm, 3);
    ui_num(d, gc.a_pats, 3);
    v[0] = (float)gc.a_shape / (float)(NAS - 1);
    v[1] = (float)gc.a_len / 3.0f;
    v[2] = (float)gc.a_harm / 127.0f;
    v[3] = (float)gc.a_pats / 127.0f;
    idm_gauges(names, vals, v, K_AMBER);
}

/* ---- HOME 4: the mixer: eight columns of dots, the bank of four K1..K4 turn bracketed ---- */
static void idm_home_mixer(void)
{
    uint32_t i, d, bank = set.sel / 4u;
    for (i = 0; i < NTRACK; i++) {
        const track_t *k = &set.trk[i];
        int32_t x = 15 + 30 * (int32_t)i;
        uint16_t col = ROLE_COL_OF(i);
        int lit = i / 4u == bank && idm_knob_lit(i % 4u);
        char v[8];
        v[0] = 'T';
        v[1] = (char)('1' + i);
        v[2] = 0;
        ui_text_c(x, 26, 1, v, i == set.sel ? K_INK : K_MID);
        ui_text_c(x, 38 + 10 * (int32_t)(i & 1u), 1, FAM_NAME[set.trk[i].fam], K_DIM);
        for (d = 0; d < 16u; d++) {
            int on = (int32_t)d * 8 < (int32_t)k->level;
            ui_disc(x, 186 - 8 * (int32_t)d, 2, on ? (k->mute ? K_DIM : col) : K_FAINT);
        }
        if (k->shin)                     /* SHATTER takes it: a shard over the column */
            cv_rect(x - 5, 58, 10, 2, set.sh_on ? K_PINK : mix565(K_PINK, K_BG, 0.6f));
        if (k->mute)
            ui_text_c(x, 194, 1, "M", K_RED);
        else if (trk_glow[i] > 0.3f)
            ui_disc(x, 197, 2, K_INK);
        {                                /* (SEL held: the SPACE, the send, in its place) */
            int sp = (plat_buttons() & 1u << B_SEL) != 0;
            ui_num(v, sp ? k->send : k->level, 3);
            cv_rect(x - 10, 216, (int32_t)k->send * 20 / 127 + 1, 2, mix565(K_CYAN, K_BG, 0.3f));
            if (sp) {
                ui_text_c(x, 206, 1, v, lit ? K_AMBER : K_CYAN);
                continue;
            }
        }
        ui_text_c(x, 206, 1, v, lit ? K_AMBER : K_MID);
    }
    ui_brackets(2 + 120 * (int32_t)bank, 22, 116, 194, 6, K_CYAN_DIM);
    ui_text(6, 224, 1, "WHITE MUTE  BLACK SHATTER  SEL: SPACE", K_DIM);
}

/* ---- EDIT 1: the steps: a column a step, its chord's notes as bars at their heights ---- */
/* ---- SEQ 1: ROLL, the track's steps as a piano roll: a keyboard down the side (two octaves showing, following the
 * cursor), the steps across. Each note a bar as long as its HOLD, as bright as it's loud, broken by its ratchets,
 * faint when it's by chance; a line on where it slides. The scale's rows lit (LOCK: only they take notes), the root's
 * lighter, the brain's chord tinted; the cursor a box: SEL puts a note there or takes it out ---- */
#define ROLL_ROWS 20
#define ROLL_RH 7
#define ROLL_X0 20
#define ROLL_CW 13
static void aa_line(float x0, float y0, float x1, float y1, uint16_t c, float a);
static void idm_edit_roll(void)
{
    const track_t *k = &set.trk[set.sel];
    const step_t *cs = &k->st[ui.cur];
    uint16_t col = ROLE_COL_OF(set.sel);
    uint32_t i, j, r = RATE16[k->rate], play = playing && s16 > pat_at ? ((s16 - 1u - pat_at) / r) % k->len : 99u;
    int32_t pen = ui.roll_pen, lo = ui.roll_lo, y0 = 34, top = y0 + ROLL_RH * ROLL_ROWS, base = trk_base(set.sel) + (int32_t)set.key;
    char a[8], b[8], c[8], d[8], info[24];
    const char *names[4] = {"STEP", "NOTE", "HOLD", "VEL"}, *vals[4] = {a, b, c, d};
    float v[4];
    static uint32_t seen = 0xFFFFFFFFu;  /* (another track, step or pattern: the cursor onto its notes) */
    if (seen != (set.sel << 16 | set.pat << 8 | ui.cur)) {
        seen = set.sel << 16 | set.pat << 8 | ui.cur;
        if (cs->on) {
            uint32_t q, best = 0;
            for (q = 1; q < cs->n; q++)
                if (abs32(cs->note[q] - pen) < abs32(cs->note[best] - pen))
                    best = q;
            ui.roll_pen = cs->note[best], pen = ui.roll_pen;
        }
    }
    if (pen < lo + 2)                    /* (the rows follow the cursor) */
        lo = pen - 2;
    if (pen > lo + ROLL_ROWS - 3)
        lo = pen - ROLL_ROWS + 3;
    ui.roll_lo = (int8_t)lo;
    for (j = 0; j < ROLL_ROWS; j++) {    /* the rows: the keyboard at the side; the scale's lit, the root's lighter,
                                          * the brain's chord tinted */
        int32_t sm = lo + (int32_t)j, y = top - ROLL_RH * ((int32_t)j + 1), m = base + sm, pc = ((m % 12) + 12) % 12;
        int black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10, in = semi_in(sm), root = ((sm % 12) + 12) % 12 == 0;
        int tone = 0;
        uint16_t bg;
        if (set.lead && br_deg >= 0 && in) {
            int32_t q, dg = ((semi_deg(sm, 0) % 7) + 7) % 7;
            for (q = 0; q < 4 && COLOUR[br_col][q] != 99; q++)
                tone |= ((dg - br_deg - COLOUR[br_col][q]) % 7 + 7) % 7 == 0;
        }
        cv_rect(0, y, 17, ROLL_RH - 1, pc == 0 ? K_INK : black ? K_FAINT : mix565(K_INK, K_BG, 0.55f));   /* the key */
        if (pc == 0) {                   /* (a C: its octave) */
            char o[4] = {'C', (char)('0' + clamp(idiv(m, 12) - 1, 0, 9)), 0, 0};
            ui_text(2, y, 1, o, K_BG);
        }
        bg = tone ? mix565(K_AMBER, K_BG, 0.84f) : root && in ? K_FAINT : in ? mix565(K_FAINT, K_BG, 0.45f) : K_BG;
        cv_rect(ROLL_X0, y, ROLL_CW * NSTEP, ROLL_RH - 1, bg);
    }
    for (i = k->len; i < NSTEP; i++)     /* past the track's length: dark */
        cv_rect(ROLL_X0 + ROLL_CW * (int32_t)i, y0, ROLL_CW, ROLL_RH * ROLL_ROWS, K_BG);
    for (i = 0; i < NSTEP; i += 4u)      /* (the beats) */
        cv_rect(ROLL_X0 + ROLL_CW * (int32_t)i - 1, y0, 1, ROLL_RH * ROLL_ROWS, K_FAINT);
    cv_rect(ROLL_X0 + ROLL_CW * (int32_t)ui.cur, y0, ROLL_CW - 1, ROLL_RH * ROLL_ROWS, mix565(K_INK, K_BG, 0.88f));
    for (i = 0; i < k->len; i++) {       /* the notes */
        const step_t *st = &k->st[i];
        int32_t x = ROLL_X0 + ROLL_CW * (int32_t)i, w = ROLL_CW * (int32_t)st->gate - 2, rr = st->rat, n;
        uint16_t cc;
        if (!st->on)
            continue;
        if (x + w > ROLL_X0 + ROLL_CW * (int32_t)k->len)
            w = ROLL_X0 + ROLL_CW * (int32_t)k->len - x - 2;
        cc = mix565(K_BG, col, 0.35f + 0.65f * (float)st->vel / 127.0f);
        if (st->chance < 100u)
            cc = mix565(cc, K_BG, 0.45f);
        for (j = 0; j < st->n; j++) {
            int32_t row = st->note[j] - lo, y;
            if (row < 0 || row >= ROLL_ROWS)
                continue;
            y = top - ROLL_RH * (row + 1);
            for (n = 0; n < rr; n++) {   /* (ratchets: the bar broken in as many) */
                int32_t sx = x + (ROLL_CW - 1) * n / rr, ex = n + 1 == rr ? x + w : x + (ROLL_CW - 1) * (n + 1) / rr - 1;
                cv_rect(sx, y, ex - sx > 1 ? ex - sx : 1, ROLL_RH - 1, set.lock || semi_in(st->note[j]) ? cc : K_PINK);
            }
        }
        if (st->slide)                   /* a slide: a line on to the next note */
            for (j = 1; j < k->len; j++) {
                const step_t *nx = &k->st[(i + j) % k->len];
                if (nx->on) {
                    int32_t y1 = top - ROLL_RH * (clamp(st->note[0] - lo, 0, ROLL_ROWS - 1) + 1) + ROLL_RH / 2,
                            y2 = top - ROLL_RH * (clamp(nx->note[0] - lo, 0, ROLL_ROWS - 1) + 1) + ROLL_RH / 2;
                    aa_line((float)(x + w), (float)y1, (float)(ROLL_X0 + ROLL_CW * (int32_t)((i + j) % k->len)), (float)y2,
                            K_INK, 0.8f);
                    break;
                }
            }
    }
    if (pen - lo >= 0 && pen - lo < ROLL_ROWS) {   /* the cursor: a box */
        int32_t x = ROLL_X0 + ROLL_CW * (int32_t)ui.cur, y = top - ROLL_RH * (pen - lo + 1) - 1;
        cv_rect(x - 1, y, ROLL_CW + 1, 1, K_INK), cv_rect(x - 1, y + ROLL_RH, ROLL_CW + 1, 1, K_INK);
        cv_rect(x - 1, y, 1, ROLL_RH + 1, K_INK), cv_rect(x + ROLL_CW - 1, y, 1, ROLL_RH + 1, K_INK);
    }
    if (play < k->len)
        cv_rect(ROLL_X0 + ROLL_CW * (int32_t)play, top + 2, ROLL_CW - 2, 2, K_AMBER);
    step_name(info, set.sel, pen);
    ui_text(4, 23, 1, info, K_INK);
    ui_text(30, 23, 1, cs->on ? (cs->n > 1u ? COLOUR_NAME[step_colour(cs, 0)] : "NOTE") : "REST", cs->on ? K_MID : K_DIM);
    if (trk_poly(set.sel))               /* (the kind the keys stamp: SEL + a key) */
        ui_text_r(198, 23, 1, COLOUR_NAME[k->brush], K_DIM);
    ui_text_r(236, 23, 1, set.lock ? "LOCK" : "FREE", set.lock ? K_AMBER : K_PINK);
    ui_num(a, ui.cur + 1u, 2);
    sc_cpy(b, info);
    if (cs->on) {
        ui_num(c, cs->gate, 2);
        ui_num(d, cs->vel, 3);
    } else
        sc_cpy(c, "-"), sc_cpy(d, "-");
    v[0] = (float)ui.cur / (float)(k->len > 1u ? k->len - 1u : 1u);
    v[1] = (float)(pen + 36) / 84.0f;
    v[2] = cs->on ? (float)(cs->gate - 1u) / 15.0f : 0.0f;
    v[3] = cs->on ? (float)cs->vel / 127.0f : 0.0f;
    idm_gauges(names, vals, v, col);
}

/* ---- EDIT 2, 3: the sound: its timbre as strata, the brightest (the attack) on top, falling as the index does ---- */
static void idm_timbre(int32_t y0, int32_t y1)
{
    const track_t *k = &set.trk[set.sel];
    const uint8_t *P = k->snd;
    float ratio = RATIO[P[SN_RATIO] >> 3], idx = (float)P[SN_INDEX] * (float)P[SN_INDEX] / (127.0f * 127.0f) * 5.0f;
    float fb = (float)P[SN_FEEDBK] * (float)P[SN_FEEDBK] / (127.0f * 127.0f) * 1.8f, fall = secs(P[SN_DECAY], 0.03f, 5.0f) * 0.6f;
    float ph = (float)(plat_ms() % 8000u) / 8000.0f;
    uint16_t col = ROLE_COL_OF(set.sel);
    uint32_t l, nl = 7;
    if (k->engine == E_WT) {             /* WT: the table itself, frame over frame; the position lit */
        voice_t tmp;
        float pos = (float)P[SN_INDEX] / 127.0f * 7.0f;
        tmp.table = (uint8_t)(P[SN_RATIO] >> 4);
        for (l = 0; l < WT_FRAMES; l++) {
            int32_t y = y0 + 6 + (int32_t)l * (y1 - y0 - 12) / (int32_t)(WT_FRAMES - 1u), x, ox = 0, oy = 0;
            float near = fm_fabsf((float)l - pos);
            uint16_t c = near < 0.5f ? K_INK : mix565(col, K_BG, fm_clampf(near * 0.18f, 0.0f, 0.75f));
            for (x = 0; x <= 224; x += 2) {
                int32_t py = y - (int32_t)(wt_read(&tmp, (float)(x % 112) / 112.0f, (float)l, 0) * 7.0f);
                if (x)
                    cv_line(ox, oy, 8 + x, py, c);
                ox = 8 + x;
                oy = py;
            }
        }
        return;
    }
    for (l = 0; l < nl; l++) {           /* the brightest (the attack) on top, falling as the envelope does */
        float tsec = (float)l * 0.25f, env = fm_exp2f(-tsec / fall * 1.4427f), prev = 0.0f, lp = 0.0f, a = 1.0f;
        int32_t y = y0 + 8 + (int32_t)l * (y1 - y0 - 16) / (int32_t)(nl - 1u), x, ox = 0, oy = 0, pass;
        uint16_t c = mix565(col, K_BG, (float)l / (float)nl * 0.8f);
        if (k->engine == E_VA) {         /* VA: the wave through a low-pass closing with the envelope */
            float fc = 30.0f * fm_exp2f((float)P[SN_FILTER] / 127.0f * 9.0f) * fm_exp2f(env * (float)P[SN_INDEX] / 127.0f * 7.0f);
            a = fm_clampf(fc / 5000.0f, 0.03f, 1.0f);   /* (a one-pole, by eye: the cycle drawn as if ~110 Hz) */
        }
        for (pass = 0; pass < 2; pass++)
            for (x = 0; x <= 224; x += 2) {
                float p = (float)x / 112.0f + ph, cc;
                if (k->engine == E_FM) {
                    float m = dsp_sin(p * ratio + fb * prev);
                    prev = m;
                    cc = dsp_sin(p + idx * (0.25f + 0.75f * env) * m);
                } else {
                    float w = (float)P[SN_RATIO] / 127.0f, f = p - fm_floorf(p), pw = w < 0.5f ? 0.5f : 0.5f - (w - 0.5f) * 0.84f;
                    float saw = 2.0f * f - 1.0f, pul = f < pw ? 1.0f : -1.0f;
                    cc = w < 0.5f ? saw * (1.0f - w * 2.0f) + pul * w * 2.0f : pul;
                    lp += (cc - lp) * a;
                    cc = lp;
                }
                if (pass == 1) {
                    if (x)
                        cv_line(ox, oy, 8 + x, y - (int32_t)(cc * 6.0f), c);
                    ox = 8 + x;
                    oy = y - (int32_t)(cc * 6.0f);
                }
            }
    }
}

static void idm_edit_sound(int shape)
{
    const track_t *k = &set.trk[set.sel];
    char a[8], b[8], c[8], d[8];
    const char *vals[4] = {a, b, c, d}, *names[4];
    float v[4];
    uint32_t i;
    const uint8_t *ix = shape ? AMP_IDX : OSC_IDX;
    if (!shape)
        idm_timbre(26, 150);
    else
        ui_text(8, 26, 1, "HOW EACH NOTE RISES AND FADES", K_MID);
    if (k->preset != NOPRESET) {         /* the sound PRESET gave it */
        char pn[20];
        sc_cpy(pn, PRESET[k->preset].name);
        ui_text_r(234, 24, 1, pn, K_DIM);
    }
    if (shape) {                         /* the envelope under it: attack, decay to the sustain, release */
        float at = secs(k->snd[SN_ATTACK], 0.0008f, 3.0f), dc = secs(k->snd[SN_DECAY], 0.03f, 6.0f) * 0.6f;
        float rl = secs(k->snd[SN_RELEASE], 0.01f, 6.0f) * 0.6f, su = (float)k->snd[SN_SUSTAIN] / 127.0f, tot;
        int32_t xa, xd, xs, xr, yb = 160, yt = 60;
        tot = at + dc + 0.5f + rl;
        xa = 8 + (int32_t)(at / tot * 224.0f);
        xd = xa + (int32_t)(dc / tot * 224.0f);
        xs = xd + (int32_t)(0.5f / tot * 224.0f);
        xr = 232;
        cv_line(8, yb, xa, yt, ROLE_COL_OF(set.sel));
        cv_line(xa, yt, xd, yb - (int32_t)(su * (float)(yb - yt)), ROLE_COL_OF(set.sel));
        cv_line(xd, yb - (int32_t)(su * (float)(yb - yt)), xs, yb - (int32_t)(su * (float)(yb - yt)), ROLE_COL_OF(set.sel));
        cv_line(xs, yb - (int32_t)(su * (float)(yb - yt)), xr, yb, ROLE_COL_OF(set.sel));
        cv_rect(8, yb + 1, 224, 1, K_FAINT);
    } else {
        cv_rect(8, 172, 176, 1, K_FAINT);
        for (i = 1; i < 176u; i++)
            cv_line(7 + (int32_t)i, 172 - scope[i - 1] / 5, 8 + (int32_t)i, 172 - scope[i] / 5, ROLE_COL_OF(set.sel));
        idm_form(set.sel, 212, 170, 16, trk_glow[set.sel]);   /* the track's form */
    }
    for (i = 0; i < 4u; i++) {
        names[i] = SND_NAME[k->engine][ix[i]];
        v[i] = (float)k->snd[ix[i]] / 127.0f;
        ui_num((char *)vals[i], k->snd[ix[i]], 3);
    }
    if (!shape && k->engine == E_WT)
        sc_cpy(a, TABLE_NAME[k->snd[SN_RATIO] >> 4]);
    if (!shape && k->engine == E_FM) {   /* the ratio as itself */
        float r = RATIO[k->snd[SN_RATIO] >> 3];
        int32_t w = (int32_t)r, f = (int32_t)((r - (float)w) * 100.0f + 0.5f);
        ui_num(a, w, 1);
        sc_cat(a, ".");
        ui_num(a + sc_len(a), f, 2);
    }
    idm_gauges(names, vals, v, ROLE_COL_OF(set.sel));
}

/* ---- EDIT: TRACK: its length and step, its register, how it plays ---- */
static void idm_edit_track(void)
{
    const track_t *k = &set.trk[set.sel];
    uint16_t col = ROLE_COL_OF(set.sel);
    uint32_t i, r = RATE16[k->rate];
    char a[8], b[8], c[8], d[8], t[24];
    const char *names[4] = {"STEPS", "RATE", "OCTAVE", "PLAYS"}, *vals[4] = {a, b, c, d};
    float v[4];
    ui_num(a, k->len, 1);                /* (the loop: so many steps, each so long) */
    sc_cpy(t, a);
    sc_cat(t, " STEPS OF ");
    sc_cat(t, RATE_NAME[k->rate]);
    ui_text(10, 32, 2, t, K_INK);
    {
        uint32_t s16n = k->len * r;      /* how long the loop is, in bars and 16ths */
        char bl[20];
        ui_num(bl, s16n / 16u, 1);
        sc_cat(bl, s16n / 16u == 1u ? " BAR" : " BARS");
        if (s16n % 16u) {
            sc_cat(bl, " + ");
            ui_num(bl + sc_len(bl), s16n % 16u, 1);
            sc_cat(bl, "/16");
        }
        sc_cpy(t, "LOOPS EVERY ");
        sc_cat(t, s16n < 16u ? "" : bl);
        if (s16n < 16u) {
            ui_num(t + sc_len(t), s16n, 1);
            sc_cat(t, "/16");
        }
        ui_text(10, 52, 1, t, K_MID);
    }
    for (i = 0; i < 64u; i++) {          /* four bars of 16ths: where the pattern starts again */
        int32_t x = 8 + 3 * (int32_t)i + 2 * (int32_t)(i / 16u);
        int start = i % (r * k->len) == 0u, step = i % r == 0u;
        cv_rect(x, start ? 68 : step ? 72 : 75, 2, start ? 14 : step ? 8 : 3, start ? col : step ? K_MID : K_DIM);
    }
    ui_text(8, 90, 1, "FOUR BARS: THE PATTERN COMES ROUND", K_DIM);
    for (i = 0; i < 6u; i++)             /* the register: the octaves, this track's lit */
        cv_rect(8 + 38 * (int32_t)i, 118, 34, 6, i + 1u == k->oct ? col : K_FAINT);
    ui_text(8, 130, 1, "C1", K_DIM);
    ui_text_r(232, 130, 1, "C7", K_DIM);
    {                                    /* PLAYS: in words, and what it means */
        static const char *const HOW[3] = {"ONE NOTE A STEP", "THE CHORD A STEP", "THE CHORD, A NOTE A 16TH"};
        int eo = trk_echo_of(set.sel);
        char w[24];
        if (eo >= 0) {
            sc_cpy(w, "ECHOES ");
            trk_name(w + sc_len(w), (uint32_t)eo);
        } else
            sc_cpy(w, HOW[k->plays]);
        ui_text(8, 150, 2, k->plays == PL_MONO ? "MONO" : k->plays == PL_POLY ? "POLY" : k->plays == PL_ARP ? "ARP" : "ECHO", K_INK);
        ui_text(8, 172, 1, w, eo >= 0 ? ROLE_COL_OF((uint32_t)eo) : K_MID);
    }
    sc_cpy(b, RATE_NAME[k->rate]);
    ui_num(c, k->oct, 1);
    if (k->plays >= PL_ECHO) {
        sc_cpy(d, "ECHO");
        d[4] = (char)('1' + k->plays - PL_ECHO);
        d[5] = 0;
    } else
        sc_cpy(d, k->plays == PL_MONO ? "MONO" : k->plays == PL_POLY ? "POLY" : "ARP");
    v[0] = (float)k->len / (float)NSTEP;
    v[1] = (float)k->rate / (float)(NRATE - 1);
    v[2] = (float)(k->oct - 1u) / 5.0f;
    v[3] = (float)k->plays / (float)(NPLAYS - 1);
    idm_gauges(names, vals, v, col);
}

/* ---- EDIT 2: STEP+: each step's hits, chance, slide and lateness ---- */
static void idm_edit_stepx(void)
{
    const track_t *k = &set.trk[set.sel];
    const step_t *cs = &k->st[ui.cur];
    uint16_t col = ROLE_COL_OF(set.sel), dim = mix565(col, K_BG, 0.6f);
    uint32_t i, j;
    char a[8], b[8], c[8], d[8];
    const char *names[4] = {"RATCHET", "CHANCE", "SLIDE", "LATE"}, *vals[4] = {a, b, c, d};
    float v[4];
    for (i = 0; i < k->len; i++) {
        const step_t *s = &k->st[i];
        int32_t x = 8 + 14 * (int32_t)i, h;
        uint16_t edge = i == ui.cur ? K_INK : K_FAINT, sc = s->on ? col : K_FAINT;
        cv_rect(x, 40, 12, 1, edge);
        cv_rect(x, 175, 12, 1, edge);
        if (!s->on)
            continue;
        for (j = 0; j < s->rat; j++)     /* the hits, side by side, nudged by LATE */
            cv_rect(x + 1 + (int32_t)s->late / 2 + (int32_t)(j * 10u / s->rat), 48, 10 / (int32_t)s->rat - 1 > 0 ? 10 / (int32_t)s->rat - 1 : 1, 22, sc);
        h = (int32_t)s->chance * 70 / 100;   /* the chance: how full the column stands */
        cv_rect(x + 3, 170 - h, 6, h, s->chance < 100u ? dim : col);
        if (s->slide && i > 0u)          /* SLIDE: tied back to the step before */
            cv_rect(x - 8, 82, 14, 2, col);
    }
    ui_num(a, cs->rat, 1);
    ui_num(b, cs->chance, 3);
    sc_cpy(c, cs->slide ? "ON" : "OFF");
    ui_num(d, cs->late, 1);
    v[0] = (float)(cs->rat - 1u) / 3.0f;
    v[1] = (float)cs->chance / 100.0f;
    v[2] = cs->slide ? 1.0f : 0.0f;
    v[3] = (float)cs->late / 7.0f;
    ui_text(8, 24, 1, trk_poly(set.sel) ? "SLIDE: MONO TRACKS" : "SLIDE GLIDES IN, NO NEW ATTACK", K_DIM);
    idm_gauges(names, vals, v, col);
}

/* ---- EDIT 5: MOTION: the LFO's shape drawn twice over, where it is now, what it moves ---- */
static void idm_edit_motion(void)
{
    const track_t *k = &set.trk[set.sel];
    uint16_t col = ROLE_COL_OF(set.sel);
    int32_t x, ox = 0, oy = 0;
    float dep = (float)k->ldepth / 63.0f;
    char a[8], b[8], c[8];
    const char *names[4] = {"SHAPE", "RATE", "DEPTH", "TARGET"}, *vals[4] = {a, b, c, LTARGET_NAME[k->ltarget]};
    float v[4];
    cv_rect(8, 100, 224, 1, K_FAINT);
    for (x = 0; x <= 224; x += 2) {      /* (the random shapes: a fixed pattern of steps, for the look) */
        float ph = (float)x / 112.0f, f = ph - fm_floorf(ph), ra, rb, y;
        uint32_t cyc = (uint32_t)(ph * 4.0f);
        ra = (float)(int32_t)(((cyc * 2654435761u) >> 8 & 255u)) / 128.0f - 1.0f;
        rb = (float)(int32_t)((((cyc + 1u) * 2654435761u) >> 8 & 255u)) / 128.0f - 1.0f;
        if (k->lshape == LS_SH || k->lshape == LS_DRIFT)
            f = ph * 4.0f - (float)cyc;
        y = lfo_shape(k->lshape, f, ra, rb) * dep;
        if (x)
            cv_line(8 + ox, oy, 8 + x, 100 - (int32_t)(y * 50.0f), col);
        ox = x;
        oy = 100 - (int32_t)(y * 50.0f);
    }
    {                                    /* now */
        int32_t px = 8 + (int32_t)(trk_lfo[set.sel].ph * 112.0f);
        ui_disc(px, 100 - (int32_t)(trk_lfo[set.sel].out * 50.0f), 3, K_INK);
    }
    ui_text(8, 164, 2, LTARGET_NAME[k->ltarget], K_INK);
    sc_cpy(a, LSHAPE_NAME[k->lshape]);
    if (k->lrate <= 5) {                 /* synced: bars, or a bar's fraction */
        if (k->lrate <= 0) {
            ui_num(b, 1 << -k->lrate, 1);
            sc_cat(b, k->lrate == 0 ? " BAR" : " BARS");
        } else {
            sc_cpy(b, "1/");
            ui_num(b + 2, 1 << k->lrate, 1);
        }
    } else {
        int32_t hz10 = (int32_t)(LFO_HZ[k->lrate - 6] * 10.0f + 0.5f);
        ui_num(b, hz10 / 10, 1);
        if (hz10 < 100) {
            sc_cat(b, ".");
            ui_num(b + sc_len(b), hz10 % 10, 1);
        }
        sc_cat(b, "HZ");
    }
    ui_num(c, k->ldepth < 0 ? -k->ldepth : k->ldepth, 2);
    if (k->ldepth < 0) {
        char t[8];
        sc_cpy(t, "-");
        sc_cat(t, c);
        sc_cpy(c, t);
    }
    v[0] = (float)k->lshape / (float)(NSHAPE - 1);
    v[1] = (float)(k->lrate - LFO_RATE_MIN) / (float)(LFO_RATE_MAX - LFO_RATE_MIN);
    v[2] = (float)(k->ldepth + 63) / 126.0f;
    v[3] = (float)k->ltarget / (float)(NLTARGET - 1);
    idm_gauges(names, vals, v, col);
}

/* ---- EDIT 6: VOICE: the engine; GLIDE as a curve; CRUSH as steps; MUTATE as where the steps have wandered ---- */
static void idm_edit_voice(void)
{
    const track_t *k = &set.trk[set.sel];
    uint16_t col = ROLE_COL_OF(set.sel), dim = mix565(col, K_BG, 0.6f);
    uint32_t i;
    int32_t x, ox = 0, oy = 0;
    char b[8], c[8], d[8];
    const char *names[4] = {"ENGINE", "GLIDE", "CRUSH", "MUTATE"}, *vals[4] = {ENGINE_NAME[k->engine], b, c, d};
    float v[4];
    ui_text(8, 28, 3, ENGINE_NAME[k->engine], K_INK);
    ui_text(8 + ui_text_w(ENGINE_NAME[k->engine], 3) + 10, 36, 1,
            k->engine == E_FM ? "TWO OPERATORS" : "SAW PULSE SUB LADDER", K_MID);
    {                                    /* GLIDE: a slide from one note up to the next */
        float g = 1.0f - fm_exp2f(-1.0f / (1.0f + (float)k->glide * 0.6f));
        float y = 0.0f;
        for (x = 0; x <= 100; x += 2) {
            int32_t py;
            y += (1.0f - y) * (g > 0.99f ? 1.0f : g) * 2.0f;
            if (y > 1.0f)
                y = 1.0f;
            py = 106 - (int32_t)(y * 30.0f);
            if (x)
                cv_line(8 + ox, oy, 8 + x, py, col);
            ox = x;
            oy = py;
        }
    }
    {                                    /* CRUSH: a sine, held and stepped as the crush would */
        uint32_t hold = 1u + k->crush / 9u, qb = k->crush > 64u ? 12u - (k->crush - 64u) / 8u : 0u;
        float held = 0.0f, q = qb ? (float)(1u << qb) / 256.0f : 0.0f;
        for (x = 0; x <= 100; x++) {
            float y = dsp_sin((float)x / 50.0f);
            if ((uint32_t)x % (hold > 1u ? hold : 1u) == 0u)
                held = q > 0.0f ? (float)(int32_t)(y * q + (y >= 0.0f ? 0.5f : -0.5f)) / q : y;
            cv_rect(128 + x, 90 - (int32_t)(held * 16.0f), 1, 1, k->crush ? col : dim);
        }
    }
    for (i = 0; i < k->len; i++) {       /* MUTATE: each step where it's written (dim) and where it is now */
        const step_t *s = &k->st[i];
        int32_t px = 8 + 14 * (int32_t)i + 6, yw, yn;
        if (!s->on)
            continue;
        yw = 176 - clamp(semi_deg(s->note[0], 0), 0, 13) * 3;
        yn = 176 - clamp(semi_deg(s->note[0], 0) + mut[set.sel][i], 0, 13) * 3;
        cv_rect(px - 4, yw, 9, 1, dim);
        if (yn != yw)
            cv_rect(px, yn < yw ? yn : yw, 1, (yn < yw ? yw - yn : yn - yw) + 1, dim);
        ui_disc(px, yn, 2, col);
    }
    ui_num(b, k->glide, 3);
    ui_num(c, k->crush, 3);
    ui_num(d, k->mutate, 3);
    v[0] = (float)k->engine;
    v[1] = (float)k->glide / 127.0f;
    v[2] = (float)k->crush / 127.0f;
    v[3] = (float)k->mutate / 127.0f;
    idm_gauges(names, vals, v, col);
}

/* ---- HOME 5: FX: the delay (its time, its feedback), SHATTER, the master filter ---- */
static void idm_home_fx(void)
{
    char a[8], b[8], c[8], d[8];
    const char *names[4] = {"DELAY", "FEEDBK", "SHATTER", "FILTER"}, *vals[4] = {a, b, c, d};
    static const char *const DLY[4] = {"1/16", "1/8", "3/16", "1/4"};
    float v[4], fb = (float)set.dfb / 127.0f * 0.85f;
    uint32_t i;
    for (i = 0; i < 9u; i++) {           /* the echoes: a 16th apart a step, fading by the feedback */
        float g = fm_exp2f(fm_log2f(fb > 0.01f ? fb : 0.01f) * (float)i);
        int32_t x = 10 + (int32_t)(i * set.dly) * 7, h = (int32_t)(g * 50.0f);
        if (x > 232 || (i && h < 1))
            break;
        cv_rect(x, 80 - h, 4, h > 0 ? h : 1, i ? mix565(K_CYAN, K_BG, 0.12f * (float)i) : K_INK);
    }
    ui_text(10, 90, 1, "DELAY", K_DIM);
    {                                    /* SHATTER: shards, more and smaller as it climbs; lit when it strikes */
        uint32_t n = 2u + set.shatter / 10u, k;
        uint16_t c0 = sh.on ? K_INK : mix565(K_PINK, K_BG, set.sh_on ? 0.3f : 0.7f);
        for (k = 0; k < n && set.shatter; k++) {
            uint32_t h = wt_hash(k * 977u + 5u);
            int32_t w = (int32_t)(36u >> (k % 4u)) + 2, x = 10 + (int32_t)(h % 200u), y = 112 + (int32_t)(h >> 9 & 63u);
            cv_rect(x, y, w, 2 + (int32_t)(h >> 20 & 3u), k % 3u ? c0 : K_PINK);
        }
        ui_text(10, 186, 1, set.sh_on ? "SHATTER ON" : "SHATTER OFF", set.sh_on ? K_PINK : K_DIM);
        ui_text(10 + ui_text_w(set.sh_on ? "SHATTER ON" : "SHATTER OFF", 1) + 8, 186, 1, "FX: TAP, OR HOLD", K_DIM);
    }
    sc_cpy(a, DLY[set.dly - 1u]);
    ui_num(b, set.dfb, 3);
    ui_num(c, set.shatter, 3);
    ui_num(d, set.cutoff, 3);
    v[0] = (float)(set.dly - 1u) / 3.0f;
    v[1] = (float)set.dfb / 127.0f;
    v[2] = (float)set.shatter / 127.0f;
    v[3] = (float)set.cutoff / 127.0f;
    idm_gauges(names, vals, v, K_PINK);
}

/* ---- EDIT 5: EDGE: the wavetable's warp and its amount, MOVE (the envelope across the table), DRIVE ---- */
static void idm_edit_edge(void)
{
    const track_t *k = &set.trk[set.sel];
    uint16_t col = ROLE_COL_OF(set.sel), dim = mix565(col, K_BG, 0.65f);
    int wt = k->engine == E_WT;
    int32_t x, ox = 0, oy = 0;
    char b[8], c[8], d[8];
    const char *names[4] = {"WARP", "AMOUNT", "MOVE", "DRIVE"}, *vals[4] = {WARP_NAME[k->wtype], b, c, d};
    float v[4], a = (float)k->wamt / 127.0f, dr = (float)k->drive * (float)k->drive / (127.0f * 127.0f) * 14.0f;
    for (x = 0; x <= 224; x++) {         /* a cycle warped (a sine, or the table's frame), then driven */
        float p = (float)(x % 112) / 112.0f, y;
        if (wt) {
            voice_t tmp;
            tmp.table = (uint8_t)(k->snd[SN_RATIO] >> 4);
            y = wt_read(&tmp, wt_warp(k->wtype, a, p), (float)k->snd[SN_INDEX] / 127.0f * 7.0f, 0);
            if (k->wtype == W_FOLD && a > 0.0f)
                y = dsp_sin(y * (0.25f + a * 1.6f));
        } else
            y = dsp_sin(p);
        if (dr > 0.0f)
            y = fm_tanhf(y * (1.0f + dr)) * (1.0f + dr * 0.08f) / (1.0f + dr * 0.25f) * 1.6f;
        y = fm_clampf(y, -1.2f, 1.2f);
        if (x)
            cv_line(8 + ox, oy, 8 + x, 96 - (int32_t)(y * 44.0f), wt || x > 112 ? col : dim);
        ox = x;
        oy = 96 - (int32_t)(y * 44.0f);
    }
    cv_rect(8, 96, 224, 1, K_FAINT);
    if (!wt)
        ui_text(8, 156, 1, "WARP AND MOVE: THE WT ENGINE", K_DIM);
    else {
        ui_text(8, 150, 2, TABLE_NAME[k->snd[SN_RATIO] >> 4], K_INK);
        ui_text(8, 172, 1, "MOVE: THE ENVELOPE ACROSS THE TABLE", K_DIM);
    }
    ui_num(b, k->wamt, 3);
    ui_num(c, k->wmove, 3);
    ui_num(d, k->drive, 3);
    v[0] = (float)k->wtype / (float)(NWARP - 1);
    v[1] = a;
    v[2] = (float)k->wmove / 127.0f;
    v[3] = (float)k->drive / 127.0f;
    idm_gauges(names, vals, v, col);
}

/* ---- GLO CPU: how much of each block's time the sound takes, and who takes it (K1: the counts back to 0) ---- */
static void idm_home_cpu(void)
{
    char t[24];
    uint32_t i;
    float pk = cpu_peak;
    uint16_t c = cpu_avg > 90.0f ? K_RED : cpu_avg > 70.0f ? K_AMBER : K_INK;
    ui_num(t, (int32_t)(cpu_avg + 0.5f), 1);
    sc_cat(t, "%");
    ui_text(8, 26, 4, t, c);
    ui_text(8, 58, 1, "AVERAGE", K_DIM);
    ui_num(t, (int32_t)(pk + 0.5f), 1);
    sc_cat(t, "%");
    ui_text(128, 26, 4, t, pk > 100.0f ? K_RED : pk > 85.0f ? K_AMBER : K_INK);
    ui_text(128, 58, 1, "WORST, 4 S", K_DIM);
    for (i = 0; i < NTRACK; i++) {       /* each track: its voices' share, now (bar) and at the worst (tick) */
        int32_t y = 74 + (int32_t)i * 14, w = (int32_t)(cpu_avg_t[i] * 1.5f), wp = (int32_t)(cpu_peak_t[i] * 1.5f);
        ui_text(8, y, 1, FAM_NAME[set.trk[i].fam], K_DIM);
        ui_text(44, y, 1, ENGINE_NAME[set.trk[i].engine], K_MID);
        cv_rect(64, y + 1, w > 150 ? 150 : w, 6, ROLE_COL_OF(i));
        if (wp > 0)
            cv_rect(64 + (wp > 150 ? 150 : wp), y, 1, 8, K_INK);
        ui_num(t, (int32_t)(cpu_avg_t[i] + 0.5f), 1);
        ui_text_r(234, y, 1, t, K_MID);
    }
    ui_text(8, 190, 1, "FX", K_DIM);
    ui_num(t, (int32_t)(cpu_avg_fx + 0.5f), 1);
    ui_text(30, 190, 1, t, K_MID);
    ui_text(64, 190, 1, "SHATTER", K_DIM);
    ui_num(t, (int32_t)(cpu_avg_sh + 0.5f), 1);
    ui_text(112, 190, 1, t, K_MID);
    ui_text(140, 190, 1, "VOICES", K_DIM);
    ui_num(t, cpu_vox, 1);
    sc_cat(t, "/");
    ui_num(t + sc_len(t), cpu_vox_peak, 1);
    ui_text(184, 190, 1, t, K_MID);
    ui_text(8, 206, 1, "OVER 100%", K_DIM);
    ui_num(t, (int32_t)cpu_over, 1);
    ui_text(70, 206, 1, t, cpu_over ? K_RED : K_MID);
    ui_text(128, 206, 1, "CLIPPED", K_DIM);
    ui_num(t, (int32_t)cpu_clip, 1);
    ui_text(180, 206, 1, t, cpu_clip ? K_AMBER : K_MID);
    ui_text(8, 224, 1, "SHED", K_DIM);
    ui_num(t, (int32_t)cpu_shed, 1);
    ui_text(40, 224, 1, t, cpu_shed ? K_AMBER : K_MID);
    ui_text(128, 224, 1, two_cores ? "2 CORES" : "1 CORE", two_cores ? K_MID : K_AMBER);
    ui_text_r(234, 224, 1, "K1: ZERO", K_DIM);
}

/* ---- GLO DEMOS: INIT (nothing written) and the three demos; K1 one, white key 1 LOAD (twice: it replaces all) ---- */

static void idm_glo_songs(void)
{
    static const char *const ABOUT[NSCENE] = {"NOTHING WRITTEN: A SOUND A TRACK", "E PHRYGIAN 116: COLD METAL CELLS",
                                              "A DORIAN 104: WARM BROKEN CHORDS", "C# LOCRIAN 138: FAST SHARDS",
                                              "F MINOR 126: COMETS, GAPS, FROST"};
    uint32_t i;
    if (ui.demo_arm && plat_ms() - ui.demo_at > 3000u)
        ui.demo_arm = 0;
    for (i = 0; i < NENTRY; i++) {
        int32_t y = 24 + (int32_t)i * 12;
        char a[12], nm[SONG_NAME + 1], lab[2] = {(char)('1' + i - NSCENE), 0};
        int at = i == ui.demo;
        if (at)
            cv_rect(4, y - 3, 232, 12, K_FAINT);
        if (i == set.song_at)
            cv_rect(8, y - 1, 3, 7, K_PINK);
        ui_text(16, y, 1, i == 0u ? "INIT" : i < NSCENE ? "DEMO" : lab, at ? K_INK : K_MID);
        if (i < NSCENE) {
            ui_text(52, y, 1, SCENE_NAME[i], at ? K_INK : K_MID);
        } else if (song_have[i - NSCENE]) {
            memcpy(nm, song_list[i - NSCENE].name, SONG_NAME);
            nm[SONG_NAME] = 0;
            if (!nm[0])
                nm[0] = 'U', nm[1] = 'N', nm[2] = 'N', nm[3] = 'A', nm[4] = 'M', nm[5] = 'E', nm[6] = 'D', nm[7] = 0;
            ui_text(52, y, 1, nm, at ? K_INK : K_DIM);
            ui_num(a, song_list[i - NSCENE].bpm, 1);
            a[song_list[i - NSCENE].bpm >= 100 ? 3 : 2] = 0;
            ui_text_r(208, y, 1, a, at ? K_INK : K_DIM);
            ui_text_r(232, y, 1, "BPM", K_DIM);
        } else
            ui_text(52, y, 1, "EMPTY", at ? K_DIM : K_FAINT);
    }
    for (i = 0; i < 3u; i++) {           /* the keys */
        static const char *const ACT[3] = {"LOAD", "SAVE", "CLEAR"};
        static const char *const KEY[3] = {"KEY 1", "KEY 2", "KEY 3"};
        int32_t x = 8 + (int32_t)i * 76;
        int armed = ui.demo_arm == i + 1u, off = ui.demo < NSCENE && i != 0u;
        cv_rect(x, 184, 72, 24, armed ? K_AMBER : K_FAINT);
        ui_text_c(x + 36, 187, 1, armed ? "AGAIN" : ACT[i], armed ? K_BG : off ? K_DIM : K_INK);
        ui_text_c(x + 36, 198, 1, KEY[i], armed ? K_BG : K_DIM);
    }
    if (ui.demo >= NSCENE) {             /* the name a SAVE gives */
        char nm[SONG_NAME + 1];
        memcpy(nm, song_pend, SONG_NAME);
        nm[SONG_NAME] = 0;
        ui_text(8, 214, 1, "NAME", K_DIM);
        ui_text(56, 214, 1, nm, K_AMBER);
        cv_rect(56 + 6 * (int32_t)song_curs, 222, 5, 1, K_INK);
        ui_text(8, 226, 1, "K2 ROLLS ONE, K3 K4 SPELL IT", K_FAINT);
    } else {
        ui_text(8, 214, 1, ABOUT[ui.demo], K_MID);
        ui_text(8, 226, 1, "K1: CHOOSE   KEY 1: LOAD", K_DIM);
    }
}

static void idm_splash(uint32_t t)
{
    float f = (float)t / (float)SPLASH_MS;
    uint32_t i;
    for (i = 0; i < NTRACK; i++) {       /* the layers settle in, from the bottom */
        float in = fm_clampf(f * 2.2f - (float)i * 0.12f, 0.0f, 1.0f);
        int32_t y = 200 - (int32_t)i * 12, w = (int32_t)(in * 200.0f);
        if (w > 0)
            cv_rect(120 - w / 2, y, w, i == 0u ? 4 : 2, ROLE_COL_OF(i));
    }
    ui_title(120, 60, 2, IDM_ROLE, 1);
    ui_text_c(120, 86, 1, IDM_VERSION, K_DIM);
}

/* ---- the forms (Mike's WAVEFORM OPTICS for SCAPE): each family a shape and a gradient of its own, stirring as the
 * track sounds ----
 *   BASS   a ribbon dipping once: gold to crimson         DRONE  three bars: teal, indigo, ice
 *   AIR    a ribbon of wires twisting twice: lavender to rose
 *   CHORD  three diamonds stacked: peach, magenta, violet PLUCK  beads joined, rising and falling: lime to aqua
 *   LEAD   a swoosh climbing away: magenta to cyan        TEXTR  glitched tiles, skewed: violet to lime
 *   PAD    a soft pillow, rings within rings: peach to rose */
typedef struct {
    uint16_t c[4];
} ramp_t;
static uint16_t ramp_at(const ramp_t *rp, float t)   /* four colours, evenly along 0..1 */
{
    float u = fm_clampf(t, 0.0f, 0.999f) * 3.0f;
    uint32_t i = (uint32_t)u;
    return mix565(rp->c[i], rp->c[i + 1u], u - (float)i);
}
static const ramp_t FORM_RAMP[NFAM] = {
    {{RGB(255, 214, 64), RGB(255, 110, 40), RGB(214, 24, 48), RGB(120, 0, 32)}},       /* BASS */
    {{RGB(10, 160, 150), RGB(70, 60, 220), RGB(90, 120, 240), RGB(120, 236, 240)}},    /* DRONE */
    {{RGB(150, 170, 255), RGB(176, 150, 230), RGB(226, 160, 200), RGB(250, 180, 190)}},/* AIR */
    {{RGB(255, 180, 110), RGB(255, 80, 150), RGB(214, 58, 240), RGB(120, 44, 224)}},   /* CHORD */
    {{RGB(214, 255, 58), RGB(150, 245, 130), RGB(70, 238, 200), RGB(30, 232, 224)}},   /* PLUCK */
    {{RGB(255, 30, 200), RGB(130, 40, 255), RGB(40, 100, 255), RGB(20, 200, 255)}},    /* LEAD */
    {{RGB(200, 60, 255), RGB(74, 107, 255), RGB(40, 230, 230), RGB(184, 255, 46)}},    /* TEXTR */
    {{RGB(248, 210, 170), RGB(214, 168, 220), RGB(200, 150, 210), RGB(240, 140, 184)}},/* PAD */
};

/* anti-aliased lines (Xiaolin Wu's), blended into what's drawn already: the wire forms */
static void aa_px(int32_t x, int32_t y, uint16_t c, float a)
{
    y += cv_oy;
    if (a > 0.0f && (uint32_t)x < cv_w && y >= cv_y0 && y < cv_y1) {
        uint32_t i = (uint32_t)y * cv_w + (uint32_t)x;
        cv_px[i] = swap16(mix565(swap16(cv_px[i]), c, a > 1.0f ? 1.0f : a));
    }
}
static void aa_line(float x0, float y0, float x1, float y1, uint16_t c, float a)
{
    int steep = fm_fabsf(y1 - y0) > fm_fabsf(x1 - x0);
    float dx, dy, g, y;
    int32_t x, xe;
    if (steep) {
        float t = x0;
        x0 = y0, y0 = t, t = x1, x1 = y1, y1 = t;
    }
    if (x0 > x1) {
        float t = x0;
        x0 = x1, x1 = t, t = y0, y0 = y1, y1 = t;
    }
    dx = x1 - x0, dy = y1 - y0;
    g = dx < 1e-4f ? 1.0f : dy / dx;
    x = (int32_t)(x0 + 0.5f), xe = (int32_t)(x1 + 0.5f);
    y = y0 + g * ((float)x - x0);
    for (; x <= xe; x++, y += g) {
        int32_t yi = (int32_t)fm_floorf(y);
        float f = y - (float)yi;
        if (steep) {
            aa_px(yi, x, c, a * (1.0f - f));
            aa_px(yi + 1, x, c, a * f);
        } else {
            aa_px(x, yi, c, a * (1.0f - f));
            aa_px(x, yi + 1, c, a * f);
        }
    }
}

static void idm_form(uint32_t t, int32_t cx, int32_t cy, int32_t r, float e)
{
    uint32_t f = set.trk[t].fam;
    const ramp_t *rp = &FORM_RAMP[f];
    float ph = (float)(plat_ms() % 6000u) / 6000.0f, fr = (float)r;
    int32_t i, x, y;
    switch (f) {
    case F_BASS: {                       /* the dip, deepening as it sounds; its colour by height */
        float th = 0.19f, prev = 0.0f;
        for (x = -r - 2; x <= r; x++) {
            float u = (float)x / fr, au = u < 0.0f ? -u : u, yc, sl, te;
            yc = au > 0.92f ? -0.45f : -0.45f + (0.8f + e * 0.12f) * (0.5f + 0.5f * dsp_sin(0.25f + au / 1.84f));
            sl = (yc - prev) * fr;       /* (the slope: thicker in the vertical where it's steep, so it reads even) */
            prev = yc;
            if (x < -r)
                continue;
            te = th * fm_sqrtf(1.0f + sl * sl);
            for (y = (int32_t)((yc - te) * fr); y <= (int32_t)((yc + te) * fr); y++)
                cv_rect(cx + x, cy + y, 1, 1, ramp_at(rp, ((float)y / fr + 0.62f) / 1.15f));
        }
        break;
    }
    case F_DRONE:                        /* three bars, the gradient along them, drifting */
        for (i = 0; i < 3; i++) {
            int32_t y0 = cy - r / 3 + i * (r / 3), h = r / 7 > 2 ? r / 7 : 2;
            for (x = -r; x <= r; x++) {
                float u = ((float)x / fr + 1.0f) * 0.5f + 0.04f * dsp_sin(ph + (float)i * 0.3f) * (1.0f + e);
                cv_rect(cx + x, y0 - h / 2, 1, h, ramp_at(rp, u));
            }
        }
        break;
    case F_AIR: {                        /* a ribbon of wires, twisting twice as it travels: the wires gather at each
                                          * twist and part between, the outer ones brightest (light through it) */
        int32_t v, k, nv = 8, n = r * 3;
        for (v = 0; v < nv; v++) {
            float tv = -1.0f + 2.0f * (float)v / (float)(nv - 1), av = tv < 0.0f ? -tv : tv;
            float vv = (tv < 0.0f ? -1.0f : 1.0f) * fm_sqrtf(av) * (0.85f + 0.15f * av);   /* (pushed to the edges) */
            float edge = av * av, px = 0.0f, py = 0.0f;
            for (k = 0; k <= n; k++) {
                float sv = (float)k / (float)n, x, y, w, env;
                env = fm_sqrtf(fm_maxf(dsp_sin(sv * 0.5f), 0.0f));
                x = -1.25f + 2.5f * sv;
                y = (0.32f + e * 0.06f) * dsp_sin(sv + 0.02f * dsp_sin(ph));
                w = 0.38f * dsp_sin(sv * 1.5f - 0.1f + 0.25f + 0.03f * dsp_sin(ph)) * env;
                x = (float)cx + x * fr;
                y = (float)cy + (y + w * vv) * fr;
                if (k) {
                    uint16_t col = mix565(ramp_at(rp, sv), K_INK, 0.15f + 0.35f * edge);
                    aa_line(px, py, x, y, col, 0.3f + 0.7f * edge);
                }
                px = x, py = y;
            }
        }
        break;
    }
    case F_CHORD:                        /* three diamonds, slabs stacked: each a thickness and a shadow on the one below */
        for (i = 2; i >= 0; i--) {
            int32_t dy = cy - r / 2 + i * (int32_t)(fr * (0.42f + e * 0.08f)), hh = r * 2 / 5, ww = r * 4 / 5;
            int32_t th = r / 10 > 2 ? r / 10 : 2, sh = r / 6 > 3 ? r / 6 : 3;
            if (i < 2)                   /* its shadow, cast down onto the slab below */
                for (y = -hh; y <= hh; y++) {
                    int32_t w = ww * (hh - (y < 0 ? -y : y)) / hh;
                    cv_rect(cx - w, dy + y + sh, 2 * w + 1, 1, mix565(ramp_at(rp, (float)(i + 1) / 3.0f), K_BG, 0.72f));
                }
            for (y = 0; y <= hh + th; y++) {   /* its edge: the lower half, deeper, the slab's thickness */
                int32_t yy = y > hh ? hh : y, w = ww * (hh - yy) / hh;
                if (w <= 0)
                    continue;
                cv_rect(cx - w, dy + y, 2 * w + 1, 1, mix565(ramp_at(rp, (float)i / 3.0f + 0.3f), K_BG, 0.45f));
            }
            for (y = -hh; y <= hh; y++) {  /* its face */
                int32_t w = ww * (hh - (y < 0 ? -y : y)) / hh;
                cv_rect(cx - w, dy + y, 2 * w + 1, 1,
                        mix565(ramp_at(rp, (float)i / 3.0f + ((float)y / (float)hh + 1.0f) * 0.16f), K_INK,
                               y < 0 ? 0.12f * (float)(-y) / (float)hh : 0.0f));
            }
        }
        break;
    case F_PLUCK: {                      /* beads joined: low, high, low, high, between; one lit as it sounds */
        static const int8_t PY[5] = {5, -2, 4, -4, 1};
        int32_t px[5], py[5];
        for (i = 0; i < 5; i++) {
            px[i] = cx - r + i * (r / 2);
            py[i] = cy + PY[i] * r / 10;
        }
        for (i = 0; i < 4; i++)
        {
            cv_line(px[i], py[i], px[i + 1], py[i + 1], ramp_at(rp, ((float)i + 0.5f) / 4.0f));
            cv_line(px[i], py[i] + 1, px[i + 1], py[i + 1] + 1, ramp_at(rp, ((float)i + 0.5f) / 4.0f));
        }
        for (i = 0; i < 5; i++) {
            int lit = e > 0.05f && (int32_t)(ph * 10.0f) % 5 == i, rad = r / 5 > 2 ? r / 5 : 2;
            uint16_t bc = ramp_at(rp, (float)i / 4.0f);
            if (lit)                     /* (sounding: a halo in its own colour) */
                ui_disc(px[i], py[i], rad + 2, mix565(bc, K_BG, 0.5f));
            ui_disc(px[i], py[i], rad, bc);
            ui_disc(px[i] - rad / 3, py[i] - rad / 3, rad / 3 > 1 ? rad / 3 : 1, mix565(bc, K_INK, 0.35f));   /* (a glint) */
        }
        break;
    }
    case F_LEAD: {                       /* a swoosh: up from the low left, a hump, a dip, away to the top right */
        static const float PX[7] = {-1.3f, -1.0f, -0.35f, 0.1f, 0.5f, 1.0f, 1.3f};
        static const float PY[7] = {1.2f, 0.85f, -0.28f, 0.22f, 0.0f, -1.0f, -1.6f}, PW[7] = {0, 0.01f, 0.15f, 0.13f, 0.09f, 0.01f, 0};
        int32_t k, n = r * 10;
        for (k = 0; k <= n; k++) {       /* (Catmull-Rom through the keys) */
            float sv = (float)k / (float)n * 3.999f, u, u2, u3, sx, sy, w;
            uint32_t j = (uint32_t)sv + 1u;
            u = sv - (float)(j - 1u), u2 = u * u, u3 = u2 * u;
#define CR(P) (0.5f * (2.0f * P[j] + (-P[j - 1u] + P[j + 1u]) * u + (2.0f * P[j - 1u] - 5.0f * P[j] + 4.0f * P[j + 1u] - P[j + 2u]) * u2 \
                       + (-P[j - 1u] + 3.0f * P[j] - 3.0f * P[j + 1u] + P[j + 2u]) * u3))
            sx = CR(PX);
            sy = CR(PY) - (j >= 4u ? e * 0.12f * u : 0.0f);
            w = fm_maxf(CR(PW), 0.0f) + 0.015f;
#undef CR
            cv_rect(cx + (int32_t)(sx * fr), cy + (int32_t)((sy - w) * fr), 2, (int32_t)(2.0f * w * fr) + 1,
                    ramp_at(rp, (float)k / (float)n));
        }
        break;
    }
    case F_TEXTR: {                      /* glitched tiles, skewed, the light from the lower left to the upper right */
        static const char *const MAP[6] = {"a.a.BB", "..BB.a", "aBB.a.", "a.BBa.", "BB.Ba.", ".a.B.a"};
        int32_t gx, gy, cw = r * 2 / 6;
        uint32_t flick = e > 0.05f ? (plat_ms() / 80u) % 6u : 9u;
        for (gy = 0; gy < 6; gy++)
            for (gx = 0; gx < 6; gx++) {
                char m = MAP[gy][gx];
                int32_t x0, y0, w, h, k;
                if (m == '.' || (uint32_t)gx == flick)
                    continue;
                w = m == 'B' ? cw : cw / 2;
                h = m == 'B' ? cw - 2 : cw / 2;
                x0 = cx - r + gx * cw + (5 - gy) * cw / 8 + (m == 'a' ? cw / 4 : 0);
                y0 = cy - r + gy * cw + (m == 'a' ? cw / 4 : 0);
                for (k = 0; k < h; k++)  /* (skewed: each row a step left) */
                    cv_rect(x0 - k / 4, y0 + k, w, 1, ramp_at(rp, (float)(gx + 5 - gy) / 10.0f));
            }
        break;
    }
    default: {                           /* PAD: a soft pillow, a dip in its top, rings within it blending, lit above */
        float b = 1.0f + 0.04f * dsp_sin(ph) + e * 0.06f, ax = fr * 1.3f * b, ay = fr * 0.82f * b;
        static const ramp_t PAD_IN = {{RGB(240, 140, 190), RGB(206, 150, 214), RGB(188, 158, 222), RGB(246, 208, 182)}};
        int32_t yy;
        for (yy = -(int32_t)ay - 2; yy <= (int32_t)ay; yy++) {
            for (x = -(int32_t)ax; x <= (int32_t)ax; x++) {
                float nx = (float)x / ax, ny = (float)yy / ay, n2, d, q, rq, edge, lt;
                if (ny < 0.0f)           /* (the dip in the top, in the middle) */
                    ny *= 1.0f + 0.14f * fm_exp2f(-nx * nx * 9.0f);
                n2 = nx * nx * nx * nx + ny * ny * ny * ny;
                if (n2 > 1.0f)
                    continue;
                d = fm_sqrtf(fm_sqrtf(n2));   /* 0 at the heart, 1 at the rim */
                q = d * 4.0f;            /* four rings: each a step, its inner edge softened */
                rq = fm_floorf(q);
                edge = q - rq;
                lt = rq / 4.0f;
                {                        /* each ring a raised band: its outer edge caught by the light (above) or
                                          * falling away (below), its inner edge a shadow cast by the ring within */
                    uint16_t c = ramp_at(&PAD_IN, lt);
                    float up = -ny;      /* (above: + ; below: -) */
                    if (rq >= 3.0f)      /* (the rim: warm cream above, lavender below) */
                        c = mix565(RGB(250, 214, 170), RGB(196, 160, 222), fm_clampf((ny + 0.6f) / 1.4f, 0.0f, 1.0f));
                    if (edge > 0.7f)     /* the outer lip */
                        c = up > 0.0f ? mix565(c, K_INK, (edge - 0.7f) * 1.2f * up)
                                      : mix565(c, K_BG, (edge - 0.7f) * 1.1f * -up);
                    if (edge < 0.3f && rq > 0.0f)   /* the shadow of the ring within, stronger below */
                        c = mix565(c, K_BG, (0.3f - edge) * (0.9f + 0.6f * fm_clampf(ny, 0.0f, 1.0f)));
                    c = mix565(c, K_INK, fm_clampf(up * 0.15f, 0.0f, 0.15f));   /* (lit from above) */
                    cv_rect(cx + x, cy + yy, 1, 1, c);
                }
            }
        }
        break;
    }
    }
}

/* PRESET turned: the sound shown a moment over the page: its form, its track, its name, which of the six */
static void idm_overlay(void)
{
    const track_t *k = &set.trk[set.sel];
    uint32_t i, at = k->preset != NOPRESET ? k->preset % FAMSIZE : 0;
    char t[20];
    cv_rect(0, 20, 240, 220, K_BG);
    idm_form(set.sel, 120, 96, 56, trk_glow[set.sel]);
    trk_name(t, set.sel);
    ui_text_c(120, 166, 1, t, ROLE_COL_OF(set.sel));
    ui_text_c(120, 180, 3, k->preset != NOPRESET ? PRESET[k->preset].name : "OWN", K_INK);
    for (i = 0; i < FAMSIZE; i++)
        ui_disc(120 - 25 + 10 * (int32_t)i, 216, 2, i == at ? K_INK : K_DIM);
}

static void idm_screen(void)
{
    char t[24], kn[12];
    key_name(kn);
    if (ui.ctx == CTX_GLO) {
        sc_cpy(t, "GLOBAL  ");
        sc_cat(t, PG_NAME[pg()]);
        idm_header(t, "", ui.page[ui.ctx], CTX_N[ui.ctx]);
        if (pg() == GP_CPU)
            idm_home_cpu();
        else
            idm_glo_songs();
    } else if (ui.ctx == CTX_HOME || ui.ctx == CTX_FX) {   /* (the song's pages, the effects': the whole of it) */
        sc_cpy(t, IDM_ROLE);
        sc_cat(t, "  ");
        sc_cat(t, pg() == HP_STRATA ? kn : PG_NAME[pg()]);
        idm_header(t, "", ui.page[ui.ctx], CTX_N[ui.ctx]);
        if (pg() == HP_STRATA)
            idm_home_strata();
        else if (pg() == HP_KEY)
            idm_home_key();
        else if (pg() == HP_BRAIN)
            idm_home_brain();
        else if (pg() == HP_SONG)
            idm_home_song();
        else if (pg() == HP_CHANCE)
            idm_home_chance();
        else if (pg() == HP_ARRANGE)
            idm_home_arrange();
        else if (pg() == HP_BREAKS)
            idm_home_breaks();
        else if (pg() == HP_FX)
            idm_home_fx();
        else
            idm_home_mixer();
    } else {
        trk_name(t, set.sel);            /* (SEQ, EDIT, ENV, LFO: the selected track's) */
        sc_cat(t, "  ");
        sc_cat(t, PG_NAME[pg()]);
        idm_header(t, "", ui.page[ui.ctx], CTX_N[ui.ctx]);
        if (pg() == EP_ROLL)
            idm_edit_roll();
        else if (pg() == EP_TRACK)
            idm_edit_track();
        else if (pg() == EP_GEN)
            idm_edit_gen();
        else if (pg() == EP_PITCH || pg() == EP_SPRAY)
            idm_edit_note(pg() == EP_SPRAY);
        else if (pg() == EP_STEPX)
            idm_edit_stepx();
        else if (pg() == EP_MOTION)
            idm_edit_motion();
        else if (pg() == EP_VOICE)
            idm_edit_voice();
        else if (pg() == EP_EDGE)
            idm_edit_edge();
        else
            idm_edit_sound(pg() == EP_SHAPE);
    }
    if (plat_ms() < ui.ov_until)
        idm_overlay();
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
    touch_on(1);
    ui.boot = plat_ms();
    ui.knob_last = -1;
    ui.redraw = 1;
}

void app_frame(void)
{
    static uint32_t last_draw;
    uint32_t now = plat_ms(), i;
    int alive = 0;
    idm_midi_in();
    idm_input();
    idm_undo_watch();
    for (i = 0; i < NTRACK; i++)
        alive |= trk_glow[i] > 0.02f;
    if (now - ui.boot < SPLASH_MS + 100u || playing || alive || (ui.msg_until && now >= ui.msg_until)
        || pg() == GP_CPU || now < ui.ov_until + 60u || (pg() >= EP_SOUND && pg() <= EP_SPRAY) || pg() == EP_GEN)
        ui.redraw = 1;
    if (ui.msg_until && now >= ui.msg_until)
        ui.msg_until = 0;
    if (ui.redraw && now - last_draw >= 33u) {   /* at most 30 frames a second */
        ui.redraw = 0;
        last_draw = now;
        idm_draw();
    }
}

#ifdef PLAT_HOST
static int step_root(const step_t *s)
{
    int32_t root;
    step_colour(s, &root);
    return s->n > 1u ? (int)(((root % 7) + 7) % 7) : (int)root;
}
int app_expect(const char *what, int *got)
{
    const track_t *k = &set.trk[set.sel];
    const step_t *s = &k->st[ui.cur];
    uint32_t i;
    if (!strcmp(what, "songat"))
        *got = set.song_at;
    else if (!strcmp(what, "songkb"))   /* slot 1's packed size, in kB (rounded up) */
        *got = song_have[0] ? (int)((song_list[0].packed + sizeof(song_hdr_t) + 1023u) / 1024u) : 0;
    else if (!strcmp(what, "entry"))
        *got = ui.demo;
    else if (!strcmp(what, "songs")) {
        uint32_t i;
        *got = 0;
        for (i = 0; i < NSONG; i++)
            *got += song_have[i];
    } else if (!strcmp(what, "playing"))
        *got = playing;
    else if (!strcmp(what, "bpm"))
        *got = set.bpm;
    else if (!strcmp(what, "key"))
        *got = set.key;
    else if (!strcmp(what, "scale"))
        *got = set.scale;
    else if (!strcmp(what, "cutoff"))
        *got = set.cutoff;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else if (!strcmp(what, "ctx"))
        *got = ui.ctx;
    else if (!strcmp(what, "page"))
        *got = ui.page[ui.ctx];
    else if (!strcmp(what, "sel"))
        *got = set.sel;
    else if (!strcmp(what, "cur"))
        *got = ui.cur;
    else if (!strcmp(what, "on"))
        *got = s->on;
    else if (!strcmp(what, "deg"))       /* the step's note as a degree of the scale (a chord: its root's, 0..6) */
        *got = step_root(s);
    else if (!strcmp(what, "notes"))     /* how many notes the step has */
        *got = s->n;
    else if (!strcmp(what, "pen"))       /* ROLL's cursor pitch, semitones */
        *got = ui.roll_pen;
    else if (!strcmp(what, "lock"))
        *got = set.lock;
    else if (!strncmp(what, "note", 4) && what[4] >= '0' && what[4] <= '3' && !what[5])   /* noteN: its Nth, semitones */
        *got = what[4] - '0' < (int)s->n ? s->note[what[4] - '0'] : -99;
    else if (!strcmp(what, "rat"))
        *got = s->rat;
    else if (!strcmp(what, "chance"))
        *got = s->chance;
    else if (!strcmp(what, "slide"))
        *got = s->slide;
    else if (!strcmp(what, "late"))
        *got = s->late;
    else if (!strcmp(what, "engine"))
        *got = k->engine;
    else if (!strcmp(what, "mutate"))
        *got = k->mutate;
    else if (!strcmp(what, "lshape"))
        *got = k->lshape;
    else if (!strcmp(what, "ltarget"))
        *got = k->ltarget;
    else if (!strcmp(what, "scene"))
        *got = set.scene;
    else if (!strcmp(what, "preset"))
        *got = k->preset;
    else if (!strcmp(what, "plays"))
        *got = k->plays;
    else if (!strcmp(what, "fam"))
        *got = k->fam;
    else if (!strcmp(what, "gaps"))
        *got = gc.gaps;
    else if (!strcmp(what, "pamt"))
        *got = gc.p_amt[set.sel];
    else if (!strcmp(what, "spray"))
        *got = gc.spray[set.sel];
    else if (!strcmp(what, "freeze"))
        *got = gc.freeze;
    else if (!strcmp(what, "ashape"))
        *got = gc.a_shape;
    else if (!strcmp(what, "arrn")) {    /* the tracks ARRANGE has in */
        uint32_t t;
        *got = 0;
        for (t = 0; t < NTRACK; t++)
            *got += !arr_out[t];
    } else if (!strcmp(what, "brdeg2"))
        *got = br_deg;
    else if (!strcmp(what, "gdest"))
        *got = gc.g[set.sel].dest;
    else if (!strcmp(what, "gplay"))
        *got = gen_play[set.sel];
    else if (!strcmp(what, "cwhat"))
        *got = gc.what;
    else if (!strcmp(what, "cwho"))
        *got = gc.who;
    else if (!strcmp(what, "rollok"))
        *got = roll_ok;
    else if (!strcmp(what, "pat"))
        *got = set.pat;
    else if (!strcmp(what, "patnext"))
        *got = pat_next;
    else if (!strcmp(what, "songlen"))
        *got = set.song_len;
    else if (!strcmp(what, "songon"))
        *got = set.song_on;
    else if (!strcmp(what, "songpos"))
        *got = song_pos;
    else if (!strcmp(what, "songcur"))
        *got = ui.song_cur;
    else if (!strcmp(what, "lead"))
        *got = set.lead;
    else if (!strcmp(what, "follow"))
        *got = set.trk[set.sel].follow;
    else if (!strcmp(what, "brdeg"))
        *got = br_deg;
    else if (!strncmp(what, "last", 4) && what[4] >= '1' && what[4] <= '8' && !what[5])   /* lastN: T N's last degree */
        *got = trk_last_deg[what[4] - '1'];
    else if (!strcmp(what, "koct"))
        *got = ui.koct;
    else if (!strcmp(what, "soct"))
        *got = idiv(semi_deg(s->note[0], 0), 7);
    else if (!strcmp(what, "rec"))
        *got = rec_on;
    else if (!strncmp(what, "st", 2) && what[2] >= '0' && what[2] <= '9') {   /* stN: step N's degree (-1: off) */
        const step_t *q = &k->st[atoi(what + 2) % NSTEP];
        *got = q->on ? step_root(q) : -1;
    } else if (!strncmp(what, "gate", 4) && what[4] >= '0' && what[4] <= '9')
        *got = k->st[atoi(what + 4) % NSTEP].gate;
    else if (!strcmp(what, "shatter"))
        *got = set.shatter;
    else if (!strcmp(what, "shon"))
        *got = set.sh_on;
    else if (!strncmp(what, "shin", 4))
        *got = set.trk[atoi(what + 4) % NTRACK].shin;
    else if (!strcmp(what, "dly"))
        *got = set.dly;
    else if (!strcmp(what, "wtype"))
        *got = k->wtype;
    else if (!strcmp(what, "drive"))
        *got = k->drive;
    else if (!strcmp(what, "brush"))
        *got = k->brush;
    else if (!strcmp(what, "gate"))
        *got = s->gate;
    else if (!strcmp(what, "glock"))
        *got = gc.g[set.sel].lock;
    else if (!strcmp(what, "glen"))
        *got = gc.g[set.sel].len;
    else if (!strcmp(what, "grange"))
        *got = gc.g[set.sel].range;
    else if (!strcmp(what, "ptime"))
        *got = gc.p_time[set.sel];
    else if (!strcmp(what, "width"))
        *got = gc.width[set.sel];
    else if (!strcmp(what, "glide"))
        *got = set.trk[set.sel].glide;
    else if (!strcmp(what, "crush"))
        *got = set.trk[set.sel].crush;
    else if (!strcmp(what, "dfb"))
        *got = set.dfb;
    else if (!strcmp(what, "alen"))
        *got = gc.a_len;
    else if (!strcmp(what, "aharm"))
        *got = gc.a_harm;
    else if (!strcmp(what, "apats"))
        *got = gc.a_pats;
    else if (!strcmp(what, "gaplen"))
        *got = gc.gap_len;
    else if (!strcmp(what, "gapkeep"))
        *got = gc.gap_keep;
    else if (!strcmp(what, "depth"))
        *got = gc.depth;
    else if (!strcmp(what, "drift"))
        *got = gc.drift;
    else if (!strcmp(what, "ldepth"))
        *got = set.trk[set.sel].ldepth;
    else if (!strcmp(what, "lrate"))
        *got = set.trk[set.sel].lrate;
    else if (!strcmp(what, "wamt"))
        *got = set.trk[set.sel].wamt;
    else if (!strcmp(what, "vel"))
        *got = set.trk[set.sel].st[ui.cur].vel;
    else if (!strcmp(what, "len"))
        *got = k->len;
    else if (!strcmp(what, "rate"))
        *got = k->rate;
    else if (!strcmp(what, "oct"))
        *got = k->oct;
    else if (!strcmp(what, "send"))
        *got = k->send;
    else if (!strcmp(what, "level"))
        *got = k->level;
    else if (!strncmp(what, "snd", 3))
        *got = k->snd[atoi(what + 3) % NSND];
    else if (!strncmp(what, "mute", 4))
        *got = set.trk[atoi(what + 4) % NTRACK].mute;
    else if (!strcmp(what, "extbpm"))
        *got = (int)(ext_bpm * 10.0f + 0.5f);
    else if (!strcmp(what, "pos16"))
        *got = (int)s16;
    else if (!strcmp(what, "voices")) {
        *got = 0;
        for (i = 0; i < NVOICE; i++)
            *got += vox[i].on;
    } else if (!strcmp(what, "held")) {  /* voices held by a key */
        *got = 0;
        for (i = 0; i < NVOICE; i++)
            *got += vox[i].on && vox[i].key && vox[i].stage < 2u;
    } else
        return 0;
    return 1;
}
#endif
