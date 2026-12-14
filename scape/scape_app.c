/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine SCAPE (0.5): the melodic half of the pair. Part of fm1-base's unity build, after the platform: gfx.c
 * (cv_*), announce.c (ann_*) and lib/touch are in scope. Shared with PULSE from core/: the drawing kit (ui.c), the
 * DSP pieces (dsp.h), the FX bus (idm_fx.c) and the MIDI clock follower (idm_clock.c).
 *
 * Eight tracks, each a fixed role, stacked as strata (T1 at the bottom):
 *   T1 BASS  T2 DRONE  T3 GHOST  T4 CHORD  T5 ARP  T6 LEAD  T7 TEXTR  T8 PAD
 * Everything is in a key and a scale. A step holds a scale degree, not a note: the poly tracks (DRONE, CHORD, ARP,
 * PAD) play the degree's chord in the step's COLOUR (up to four notes), voiced by VOICING (CLOSE moves each note the
 * least it can from the last chord). ARP plays its chord's notes one a 16th, up over two octaves. GHOST echoes LEAD a
 * third higher, three 16ths late (and plays its own steps too). Every track: a two-operator FM voice (feedback, an
 * index that falls with the decay, a low-pass), its own step length (1/16 .. 1/1) and pattern length (1..16 steps),
 * so the layers drift against each other; a send into the shared delay and reverb.
 *
 * The encoders mean the same everywhere:  SELECT the page   ALGO the track   K1..K4 the page
 *   HOME  1 STRATA   K: KEY SCALE TEMPO FILTER     white keys play the track's chords, I..VII and up an octave
 *         2 KEY      K: KEY SCALE TEMPO FILTER     (the same; the scale and its chords shown)
 *         3 MIXER    K: four tracks' levels        white keys mute T1..T8
 *   EDIT  1 STEPS    K: STEP COLOUR VOICING LENGTH white keys write the degree and move on, the top key a rest,
 *                                                  SEL clears the step
 *         2 SOUND    K: RATIO INDEX ATTACK RELEASE
 *         3 SHAPE    K: FEEDBK DECAY SUSTAIN FILTER
 *         4 TRACK    K: LENGTH RATE OCTAVE SPACE
 *   PLAY the clock (and MIDI clock in: another unit's START, STOP and tempo lead), SAVE keeps everything. */
#include <stddef.h>
#ifdef PLAT_HOST
#include <string.h>
#include <stdlib.h>
#endif
#include "fastmath.h"
#include "ui.c"
#include "dsp.h"
#include "idm_fx.c"
#include "idm_clock.c"

#define IDM_ROLE "SCAPE"
#define IDM_VERSION "0.5 STRATA"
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
#define ROLE_COL_OF(t) TRACK_COLOUR[t]   /* each track its colour (core/ui.c), the same eight as PULSE's */

/* ------------------------------------------------------------------ the theory --- */
enum { T_BASS, T_DRONE, T_GHOST, T_CHORD, T_ARP, T_LEAD, T_TEXTR, T_PAD };
static const char *const ROLE[NTRACK] = {"BASS", "DRONE", "GHOST", "CHORD", "ARP", "LEAD", "TEXTR", "PAD"};
static const uint8_t ROLE_POLY[NTRACK] = {0, 1, 0, 1, 1, 0, 0, 1};
static const float ROLE_PAN[NTRACK] = {0.0f, 0.0f, 0.35f, -0.2f, 0.3f, -0.1f, -0.4f, 0.15f};
static const float ROLE_GAIN[NTRACK] = {1.7f, 1.0f, 1.0f, 1.2f, 1.2f, 1.0f, 1.0f, 1.0f};   /* (the mix's shape at
                                          * equal levels: the bass forward) */
static const float ROLE_DETUNE[NTRACK] = {0.0f, 4.0f, 0.0f, 3.0f, 0.0f, 0.0f, 0.0f, 7.0f};   /* cents, poly notes */

#define NSCALE 7
static const uint8_t SCALE[NSCALE][7] = {
    {0, 2, 4, 5, 7, 9, 11},              /* MAJOR */
    {0, 2, 3, 5, 7, 8, 10},              /* MINOR */
    {0, 2, 3, 5, 7, 9, 10},              /* DORIAN */
    {0, 1, 3, 5, 7, 8, 10},              /* PHRYGIAN */
    {0, 2, 4, 6, 7, 9, 11},              /* LYDIAN */
    {0, 2, 4, 5, 7, 9, 10},              /* MIXOLYDIAN */
    {0, 2, 3, 5, 7, 8, 11},              /* HARMONIC MINOR */
};
static const char *const SCALE_NAME[NSCALE] = {"MAJOR", "MINOR", "DORIAN", "PHRYG", "LYDIAN", "MIXO", "HARMIN"};
static const char *const SCALE_ABBR[NSCALE] = {"MAJ", "MIN", "DOR", "PHR", "LYD", "MIX", "HMN"};
static const char *const NOTE_NAME[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/* a step's COLOUR: its chord as scale steps up from the degree (99: none) */
#define NSHAPE 8
static const int8_t SHAPE[NSHAPE][4] = {
    {0, 99, 99, 99},                     /* NOTE */
    {0, 2, 4, 99},                       /* TRIAD */
    {0, 2, 4, 6},                        /* 7TH */
    {0, 4, 6, 8},                        /* 9TH: the root, fifth, seventh and ninth (the jazzier) */
    {0, 1, 4, 99},                       /* SUS2 */
    {0, 3, 4, 99},                       /* SUS4 */
    {0, 2, 4, 8},                        /* ADD9 (the brighter) */
    {0, 4, 9, 99},                       /* OPEN: root, fifth, tenth */
};
static const char *const SHAPE_NAME[NSHAPE] = {"NOTE", "TRIAD", "7TH", "9TH", "SUS2", "SUS4", "ADD9", "OPEN"};
#define NVOICING 3
static const char *const VOICING_NAME[NVOICING] = {"CLOSE", "DROP", "SPREAD"};

#define NRATE 5
static const uint8_t RATE16[NRATE] = {1, 2, 4, 8, 16};    /* 16ths a step */
static const char *const RATE_NAME[NRATE] = {"1/16", "1/8", "1/4", "1/2", "1/1"};

/* ------------------------------------------------------------------ settings --- */
enum { SN_RATIO, SN_INDEX, SN_ATTACK, SN_RELEASE, SN_FEEDBK, SN_DECAY, SN_SUSTAIN, SN_FILTER, NSND };
static const char *const SND_NAME[NSND] = {"RATIO", "INDEX", "ATTACK", "RELEASE", "FEEDBK", "DECAY", "SUSTAIN",
                                           "FILTER"};
typedef struct {
    uint8_t on, deg, shape, voicing, gate, vel, rsv[2];   /* deg 0..13 (two octaves of the scale); gate in steps */
} step_t;
typedef struct {
    step_t st[NSTEP];
    uint8_t len, rate, oct, level, mute, send, brush, rsv;   /* brush: the COLOUR the keys play and write */
    uint8_t snd[NSND];
} track_t;
typedef struct {
    uint32_t magic;
    track_t trk[NTRACK];
    uint8_t bpm, key, scale, cutoff, sel, rsv[3];
} settings_t;
#define SET_MAGIC 0x53434105u            /* "SCA" 5 */
static settings_t set;
static uint8_t set_dirty;

static void idm_settings_defaults(void)
{
    /* the sounds:            RATIO INDEX ATTACK RELEASE FEEDBK DECAY SUSTAIN FILTER */
    static const uint8_t SND[NTRACK][NSND] = {
        {16, 48, 0, 34, 22, 52, 64, 68},      /* BASS: round, a little bite */
        {8, 26, 96, 104, 12, 110, 110, 46},   /* DRONE: half ratio, slow, dark */
        {32, 24, 18, 62, 0, 40, 30, 66},      /* GHOST: hollow and soft */
        {16, 42, 6, 58, 16, 46, 44, 70},      /* CHORD */
        {16, 52, 0, 44, 28, 30, 8, 78},       /* ARP: a pluck */
        {16, 46, 14, 52, 62, 62, 72, 68},     /* LEAD: reedy (the feedback) */
        {24, 20, 72, 84, 122, 72, 52, 80},    /* TEXTR: breath (the feedback as noise) */
        {16, 24, 98, 104, 30, 104, 92, 58},   /* PAD */
    };
    static const uint8_t RATE[NTRACK] = {1, 4, 0, 1, 1, 1, 0, 3}, LEN[NTRACK] = {16, 2, 16, 16, 16, 13, 11, 4};
    static const uint8_t OCT[NTRACK] = {2, 2, 5, 4, 4, 5, 5, 4}, LEVEL[NTRACK] = {110, 52, 70, 76, 84, 100, 64, 42};
    static const uint8_t SEND[NTRACK] = {0, 40, 96, 50, 64, 60, 96, 72};
    static const uint8_t BRUSH[NTRACK] = {0, 7, 0, 1, 2, 0, 0, 2};
    /* the first pattern, in D minor: i VI | III VII, a half bar each (two bars) */
    static const uint8_t PROG[4] = {0, 5, 2, 6};
    uint32_t t, i;
    memset(&set, 0, sizeof set);
    set.magic = SET_MAGIC;
    for (t = 0; t < NTRACK; t++) {
        track_t *k = &set.trk[t];
        k->len = LEN[t];
        k->rate = RATE[t];
        k->oct = OCT[t];
        k->level = LEVEL[t];
        k->send = SEND[t];
        k->brush = BRUSH[t];
        for (i = 0; i < NSND; i++)
            k->snd[i] = SND[t][i];
        for (i = 0; i < NSTEP; i++) {
            k->st[i].gate = 1;
            k->st[i].vel = 100;
            k->st[i].shape = BRUSH[t];
        }
    }
#define ST(t, i, d, sh, g) (set.trk[t].st[i] = (step_t){1, d, sh, 0, g, 100, {0, 0}})
    for (i = 0; i < 4u; i++) {
        uint32_t d = PROG[i];
        /* BASS, in 1/8s: the root, its octave on the and, a push into the next */
        ST(T_BASS, i * 4u, d, 0, 2);
        ST(T_BASS, i * 4u + 2u, d + 7u, 0, 1);
        ST(T_BASS, i * 4u + 3u, d, 0, 1);
        /* CHORD, in 1/8s: on the beat and an anticipation */
        ST(T_CHORD, i * 4u, d, i == 3u ? 5 : i == 1u ? 6 : 1, 2);
        if (i != 3u)
            ST(T_CHORD, i * 4u + 3u, d, 1, 1);
        else
            ST(T_CHORD, i * 4u + 3u, d, 1, 1);
        /* ARP, in 1/8s: the chord held for the half bar, run in 16ths */
        ST(T_ARP, i * 4u, d, 2, 4);
        /* PAD, in 1/2s: the progression slowly */
        ST(T_PAD, i, d, i == 1u ? 6 : 2, 1);
    }
    ST(T_DRONE, 0, 0, 7, 2);              /* DRONE: the tonic, held two bars at a time */
    /* LEAD, 13 eighths against the two-bar loop: it lands somewhere new each time round */
    ST(T_LEAD, 0, 9, 0, 2);
    ST(T_LEAD, 3, 8, 0, 1);
    ST(T_LEAD, 4, 7, 0, 3);
    ST(T_LEAD, 8, 11, 0, 1);
    ST(T_LEAD, 9, 9, 0, 2);
    ST(T_LEAD, 11, 4, 0, 2);
    /* TEXTR, 11 sixteenths: a few breaths, high */
    ST(T_TEXTR, 0, 11, 0, 3);
    ST(T_TEXTR, 6, 13, 0, 4);
#undef ST
    set.bpm = 92;
    set.key = 2;                         /* D */
    set.scale = 1;                       /* MINOR */
    set.cutoff = 127;
    set.sel = T_CHORD;
}

static int idm_settings_ok(void)
{
    uint32_t t, i;
    if (set.magic != SET_MAGIC || set.bpm < 40u || set.bpm > 200u || set.key > 11u || set.scale >= NSCALE
        || set.cutoff > 127u || set.sel >= NTRACK)
        return 0;
    for (t = 0; t < NTRACK; t++) {
        const track_t *k = &set.trk[t];
        if (k->len < 1u || k->len > NSTEP || k->rate >= NRATE || k->oct > 7u || k->level > 127u || k->send > 127u
            || k->brush >= NSHAPE)
            return 0;
        for (i = 0; i < NSND; i++)
            if (k->snd[i] > 127u)
                return 0;
        for (i = 0; i < NSTEP; i++)
            if (k->st[i].deg > 13u || k->st[i].shape >= NSHAPE || k->st[i].voicing >= NVOICING || k->st[i].gate < 1u
                || k->st[i].gate > NSTEP)
                return 0;
    }
    return 1;
}

/* a scale degree (any, from the key's root an octave above base) as a MIDI note */
static int32_t deg_note(int32_t deg, int32_t base)
{
    int32_t o = deg >= 0 ? deg / 7 : -((6 - deg) / 7), d = deg - 7 * o;
    return base + (int32_t)set.key + 12 * o + (int32_t)SCALE[set.scale][d];
}
static int32_t trk_base(uint32_t t) { return 12 * ((int32_t)set.trk[t].oct + 1); }

/* a step's chord, voiced: up to four notes. CLOSE: each note the octave nearest to where the track's last chord sat
 * (the voices move the least they can); DROP: the second from the top down an octave; SPREAD: the root down an
 * octave, the rest above */
static float trk_centre[NTRACK];
static uint32_t chord_notes(uint32_t t, const step_t *s, int32_t *out)
{
    int32_t base = trk_base(t), n = 0, i, j;
    const int8_t *sh = SHAPE[ROLE_POLY[t] ? s->shape : 0];
    float c = trk_centre[t] > 0.0f ? trk_centre[t] : (float)(base + 7), sum = 0.0f;
    for (i = 0; i < 4 && sh[i] != 99; i++) {
        int32_t note = deg_note((int32_t)s->deg + sh[i], base);
        if (ROLE_POLY[t] && s->voicing != 2u) {   /* (CLOSE, DROP) to the octave nearest the centre */
            while ((float)note - c > 6.0f)
                note -= 12;
            while (c - (float)note > 6.0f)
                note += 12;
        }
        out[n++] = note;
    }
    for (i = 1; i < n; i++)              /* low to high, no note twice */
        for (j = i; j > 0 && out[j] < out[j - 1]; j--) {
            int32_t x = out[j];
            out[j] = out[j - 1];
            out[j - 1] = x;
        }
    for (i = 1; i < n; i++)
        if (out[i] <= out[i - 1])
            out[i] += 12;
    if (ROLE_POLY[t] && s->voicing == 1u && n >= 3)
        out[n - 2] -= 12;
    if (ROLE_POLY[t] && s->voicing == 2u && n >= 2)
        out[0] -= 12;
    for (i = 0; i < n; i++)
        sum += (float)out[i];
    if (ROLE_POLY[t] && n) {             /* the centre follows, held near the track's own register */
        float home = (float)(base + 7);
        c += (sum / (float)n - c) * 0.6f;
        trk_centre[t] = fm_clampf(c, home - 5.0f, home + 5.0f);
    }
    return (uint32_t)n;
}

/* ------------------------------------------------------------------ the voices --- */
static volatile uint8_t playing;
static volatile uint32_t s16;           /* the next 16th to play, since PLAY */
#define NVOICE 16
static const float RATIO[16] = {0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 2.5f, 3.0f, 3.5f,
                                4.0f,  5.0f, 6.0f, 7.0f, 8.0f, 9.0f, 11.0f, 13.0f};
typedef struct {
    float pc, pm, prev, f, ratio, index, ienv, ki, fb;   /* FM: phases (turns), cycles a sample, the index falling */
    float amp, sus, ka, kd, kr, gain, pl, pr;            /* the envelope; the voice's level and pan */
    float last, dc;                      /* its last output; a stolen voice's, fading (no click) */
    svf_c_t fc;
    svf_t sf;
    uint32_t age;
    uint8_t on, stage, trk, left, key;   /* stage 0 attack, 1 decay, 2 release; left: 16ths to the release
                                          * (255: held, a key's); key: the key holding it, + 1 */
} voice_t;
static voice_t vox[NVOICE];
static uint32_t vox_age;
static volatile float trk_glow[NTRACK];  /* each track's last note, falling: the screens see it */
static volatile int8_t trk_last_deg[NTRACK];

static float secs(uint8_t p, float lo, float hi) { return lo * fm_exp2f((float)p / 127.0f * fm_log2f(hi / lo)); }

static void voice_release(voice_t *v)
{
    if (v->on && v->stage < 2u)
        v->stage = 2;
}

static void trk_release(uint32_t t)      /* the track's notes let go (a key's held ones too) */
{
    uint32_t i;
    for (i = 0; i < NVOICE; i++)
        if (vox[i].on && vox[i].trk == t)
            voice_release(&vox[i]);
}

static void voice_on(uint32_t t, int32_t note, float vel, uint32_t left, uint32_t key, float cents)
{
    const track_t *k = &set.trk[t];
    const uint8_t *P = k->snd;
    uint32_t i, pick = 0;
    voice_t *v;
    float pan, cut;
    float quiet = 1e9f;
    for (i = 0; i < NVOICE; i++) {       /* a free one; else the quietest letting go; else the quietest */
        float score;
        if (!vox[i].on) {
            pick = i;
            quiet = -1.0f;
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
    v->pc = v->pm = v->prev = 0.0f;
    v->sf.ic1 = v->sf.ic2 = 0.0f;
    v->f = dsp_note_f((float)note + cents * 0.01f) / SR;
    v->ratio = RATIO[P[SN_RATIO] >> 3];
    v->index = (float)P[SN_INDEX] * (float)P[SN_INDEX] / (127.0f * 127.0f) * 5.0f * (0.6f + 0.4f * vel);
    v->ienv = 1.0f;
    v->ki = dsp_fall(secs(P[SN_DECAY], 0.03f, 5.0f) * 0.6f);
    v->fb = (float)P[SN_FEEDBK] * (float)P[SN_FEEDBK] / (127.0f * 127.0f) * 1.8f;   /* (past ~1: noise) */
    v->amp = 0.0f;
    v->stage = 0;
    v->ka = 1.0f - dsp_fall(secs(P[SN_ATTACK], 0.0008f, 3.0f) * 0.4f);
    v->kd = dsp_fall(secs(P[SN_DECAY], 0.03f, 6.0f) * 0.3f);
    v->kr = dsp_fall(secs(P[SN_RELEASE], 0.01f, 6.0f) * 0.3f);
    v->sus = (float)P[SN_SUSTAIN] / 127.0f;
    cut = 70.0f * fm_exp2f((float)P[SN_FILTER] / 127.0f * 7.9f) * (0.8f + 0.4f * vel);
    v->fc = svf_coef(svf_g(cut), 1.1f);
    v->gain = vel * (float)k->level / 127.0f * 0.15f * ROLE_GAIN[t];
    pan = fm_clampf(ROLE_PAN[t] + cents * 0.02f, -1.0f, 1.0f);
    v->pl = 1.0f - (pan > 0.0f ? pan : 0.0f) * 0.7f;
    v->pr = 1.0f + (pan < 0.0f ? pan : 0.0f) * 0.7f;
    v->trk = (uint8_t)t;
    v->left = (uint8_t)(left > 255u ? 255u : left);
    v->key = (uint8_t)key;
    v->age = ++vox_age;
    v->on = 1;
    trk_glow[t] = 1.0f;
}

static float snd_l[APP_BLOCK], snd_r[APP_BLOCK];   /* the dry mix being built; the sends go to fx_snd_* */

static void voices_render(uint32_t at, uint32_t n)   /* audio interrupt: every voice, samples at .. at+n-1 */
{
    uint32_t i, j;
    for (j = 0; j < NVOICE; j++) {
        voice_t *v = &vox[j];
        float send, sd, sr;
        if (!v->on)
            continue;
        send = (float)set.trk[v->trk].send / 127.0f;
        sd = send * 0.45f;
        sr = send * 0.6f;
        for (i = at; i < at + n; i++) {
            float m, c, y;
            m = dsp_sin(v->pm + v->fb * v->prev);
            v->prev = m;
            c = dsp_sin(v->pc + v->index * (0.25f + 0.75f * v->ienv) * m);
            v->pm += v->f * v->ratio;
            v->pc += v->f;
            if (v->pm >= 64.0f)          /* (phases kept small: float precision) */
                v->pm -= 64.0f;
            if (v->pc >= 64.0f)
                v->pc -= 64.0f;
            v->ienv *= v->ki;
            if (v->stage == 0u) {
                v->amp += (1.05f - v->amp) * v->ka;
                if (v->amp >= 1.0f) {
                    v->amp = 1.0f;
                    v->stage = 1;
                }
            } else if (v->stage == 1u)
                v->amp = v->sus + (v->amp - v->sus) * v->kd;
            else
                v->amp *= v->kr;
            y = svf_tick(&v->sf, c, &v->fc).lp * v->amp * v->gain + v->dc;
            v->dc *= 0.985f;
            v->last = y;
            snd_l[i] += y * v->pl;
            snd_r[i] += y * v->pr;
            fx_snd_d[i] += y * sd;
            fx_snd_r[i] += y * sr;
        }
        if (v->stage == 2u && v->amp < 0.0005f)
            v->on = 0;
        if (send > 0.0f)
            fx_sent = 1;
    }
}

/* ---------------------------------------------------------------- the clock --- */
static float s16_acc;                    /* samples into the current 16th */
static volatile uint32_t bar_n;          /* the follower's place: bars since PLAY (from 1), and how far into it */
static volatile float bar_frac;
static int32_t arp_notes[4];
static uint32_t arp_n, arp_i, arp_left;
typedef struct {
    uint32_t due;
    int8_t deg;
    float vel;
} echo_t;
#define NECHO 8
static echo_t echo_q[NECHO];
static uint32_t echo_n;
#define GHOST_LATE 3u                    /* 16ths */

static float idm_bpm(void) { return ext_bpm > 0.0f ? ext_bpm * ext_trim : (float)set.bpm; }

static void play_step(uint32_t t, const step_t *s, float vel)
{
    const track_t *k = &set.trk[t];
    uint32_t n, i, left = (uint32_t)s->gate * RATE16[k->rate];
    int32_t notes[4];
    trk_last_deg[t] = (int8_t)s->deg;
    if (t == T_ARP) {                    /* the arp: holds the chord, plays it out a 16th at a time */
        arp_n = chord_notes(t, s, arp_notes);
        arp_i = 0;
        arp_left = left;
        trk_glow[t] = 1.0f;
        return;
    }
    n = chord_notes(t, s, notes);
    if (ROLE_POLY[t] || t == T_BASS || t == T_LEAD || t == T_GHOST)
        trk_release(t);
    vel *= 1.0f / (1.0f + 0.25f * (float)(n - 1u));   /* (a chord no louder than its notes' worth) */
    for (i = 0; i < n; i++)
        voice_on(t, notes[i], vel, left, 0,
                 n > 1u ? ROLE_DETUNE[t] * ((float)i - 0.5f * (float)(n - 1u)) / (float)n * 2.0f : 0.0f);
    if (t == T_LEAD && echo_n < NECHO) {  /* the ghost's echo, a third up */
        echo_q[echo_n].due = s16 + GHOST_LATE;
        echo_q[echo_n].deg = (int8_t)(s->deg + 2u);
        echo_q[echo_n].vel = vel * 0.7f;
        echo_n++;
    }
}

static void idm_tick(void)               /* audio interrupt: one 16th */
{
    uint32_t t, i;
    for (i = 0; i < NVOICE; i++)         /* the gates count down */
        if (vox[i].on && vox[i].stage < 2u && vox[i].left != 255u && (vox[i].left == 0u || --vox[i].left == 0u))
            voice_release(&vox[i]);
    for (t = 0; t < NTRACK; t++) {
        const track_t *k = &set.trk[t];
        uint32_t r = RATE16[k->rate], pos;
        const step_t *s;
        if (s16 % r)
            continue;
        pos = (s16 / r) % k->len;
        s = &k->st[pos];
        if (!s->on || k->mute)
            continue;
        play_step(t, s, (float)s->vel / 127.0f * (pos == 0u ? 1.0f : 0.92f));
    }
    if (arp_left) {                      /* the arp's next note */
        if (arp_n && !set.trk[T_ARP].mute) {
            int32_t note = arp_notes[arp_i % arp_n] + 12 * (int32_t)((arp_i / arp_n) & 1u);
            trk_release(T_ARP);
            voice_on(T_ARP, note, arp_i % arp_n == 0u ? 0.9f : 0.7f, 1, 0, 0.0f);
        }
        arp_i++;
        arp_left--;
    }
    for (i = 0; i < echo_n;) {           /* the ghost's echoes come due */
        if ((int32_t)(echo_q[i].due - s16) <= 0) {
            if (!set.trk[T_GHOST].mute) {
                step_t g = {1, (uint8_t)(echo_q[i].deg > 13 ? 13 : echo_q[i].deg), 0, 0, 1, 0, {0, 0}};
                trk_release(T_GHOST);
                trk_last_deg[T_GHOST] = (int8_t)g.deg;
                voice_on(T_GHOST, deg_note(echo_q[i].deg, trk_base(T_GHOST)), echo_q[i].vel, 2, 0, 0.0f);
            }
            echo_q[i] = echo_q[--echo_n];
        } else
            i++;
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

/* ------------------------------------------------------------------ the sound --- */
static svf_t master_f[2];
static float gain_now;
#define SCOPE_N 224
static int8_t scope[SCOPE_N];
static volatile float out_level;

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i, at = 0;
    float gain = (float)master_q12 / 4096.0f * 8300000.0f, g = 0.0f, pk = 0.0f;
    int filt = set.cutoff < 127u;
    fx_par_t fp;
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    for (i = 0; i < n; i++)
        snd_l[i] = snd_r[i] = fx_snd_d[i] = fx_snd_r[i] = 0.0f;
    fx_sent = 0;
    while (at < n) {                     /* render to each 16th's edge, play it, go on */
        float spb = SR * 15.0f / idm_bpm();
        uint32_t m = n - at;
        if (playing) {
            float to = spb - s16_acc;
            if (to <= 0.0f) {
                idm_tick();
                s16++;
                s16_acc -= spb;
                if (s16_acc < 0.0f)
                    s16_acc = 0.0f;
                continue;
            }
            if ((float)m > to)
                m = (uint32_t)to + 1u;
            if (m > n - at)
                m = n - at;
            s16_acc += (float)m;
        }
        voices_render(at, m);
        at += m;
    }
    idm_place();
    {
        float bar_s = 240.0f / idm_bpm();
        fp.dly_frames = 3.0f / 16.0f * bar_s * FX_SR;   /* a dotted eighth */
        fp.fb = 0.42f;
        fp.tone = 0.22f;
        fp.spread = 0.85f;
        fp.size = 0.9f;
        fp.decay = 4.5f;
        fp.damp = 0.3f;
        fp.d2r = 0.35f;
        if (fp.dly_frames > (float)(FX_DLY_MAX - 4u))
            fp.dly_frames = (float)(FX_DLY_MAX - 4u);
        fx_render(snd_l, snd_r, n, &fp, fx_sent);
    }
    if (filt)                            /* FILTER: the master low-pass, 120 Hz .. open */
        g = svf_g(120.0f * fm_exp2f((float)set.cutoff / 127.0f * 7.4f));
    for (i = 0; i < n; i++) {
        float l = snd_l[i], r = snd_r[i];
        if (filt) {
            l = svf_run(&master_f[0], l, g, 1.1f).lp;
            r = svf_run(&master_f[1], r, g, 1.1f).lp;
        }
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
    for (i = 0; i < NTRACK; i++)
        trk_glow[i] *= 0.95f;
}

void app_panic(void)
{
    uint32_t i;
    playing = 0;
    for (i = 0; i < NVOICE; i++)
        vox[i].on = 0;
    arp_left = 0;
    echo_n = 0;
}

void app_init(void)
{
    if (plat_store_load(OBJ_SETTINGS, &set, sizeof set) != (int)sizeof set || !idm_settings_ok())
        idm_settings_defaults();
}

static void idm_play_from_top(void)
{
    uint32_t t;
    s16 = 0;
    s16_acc = SR * 15.0f / idm_bpm();    /* the first 16th at once */
    arp_left = 0;
    echo_n = 0;
    for (t = 0; t < NTRACK; t++)
        trk_centre[t] = 0.0f;
}

static void idm_stop(void)
{
    uint32_t i;
    playing = 0;
    arp_left = 0;
    echo_n = 0;
    for (i = 0; i < NVOICE; i++)
        if (vox[i].key == 0u)
            voice_release(&vox[i]);
}

/* ------------------------------------------------------------------------ UI --- */
#define SPLASH_MS 1800u
enum { CTX_HOME, CTX_EDIT };
enum { HP_STRATA, HP_KEY, HP_MIXER, NHOME };
enum { EP_STEPS, EP_SOUND, EP_SHAPE, EP_TRACK, NEDIT };
static const char *const HOME_PAGE[NHOME] = {"STRATA", "KEY", "MIXER"};
static const char *const EDIT_PAGE[NEDIT] = {"STEPS", "SOUND", "SHAPE", "TRACK"};
static struct {
    uint32_t keys, btn, boot, knob_at, msg_until;
    int32_t knob_last;
    char msg[2][20];
    uint8_t ctx, page[2], redraw, cur, chord_key;   /* cur: the STEPS page's step; chord_key: the last chord key + 1 */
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
    const char *r = ROLE[t];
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
static void idm_chord_key(uint32_t k, int w, uint32_t vel)
{
    uint32_t t = set.sel, n, i;
    int32_t notes[4];
    step_t s = {1, (uint8_t)w, set.trk[t].brush, 0, 1, 100, {0, 0}};
    n = chord_notes(t, &s, notes);
    for (i = 0; i < NVOICE; i++)         /* (a new chord on a mono track takes over) */
        if (vox[i].on && vox[i].trk == t && (!ROLE_POLY[t] || vox[i].key))
            voice_release(&vox[i]);
    for (i = 0; i < n; i++)
        voice_on(t, notes[i], 0.35f + 0.65f * (float)vel / 127.0f, 255u, k + 1u,
                 n > 1u ? ROLE_DETUNE[t] * ((float)i - 0.5f * (float)(n - 1u)) / (float)n * 2.0f : 0.0f);
    trk_last_deg[t] = (int8_t)w;
    ui.chord_key = (uint8_t)(w + 1);
}

static void idm_key_up(uint32_t k)
{
    uint32_t i;
    for (i = 0; i < NVOICE; i++)
        if (vox[i].on && vox[i].key == k + 1u) {
            vox[i].key = 0;
            vox[i].left = 0;
            voice_release(&vox[i]);
        }
}

static void idm_write_step(int w)        /* STEPS: a degree (or, the top key, a rest) at the step, then on */
{
    track_t *k = &set.trk[set.sel];
    step_t *s = &k->st[ui.cur];
    if (w >= 15)
        s->on = 0;
    else {
        s->on = 1;
        s->deg = (uint8_t)(w > 13 ? 13 : w);
        s->shape = k->brush;
        if (!s->gate)
            s->gate = 1;
        if (!s->vel)
            s->vel = 100;
    }
    ui.cur = (uint8_t)((ui.cur + 1u) % k->len);
    set_dirty = 1;
}

static uint8_t bump(uint8_t v, int32_t e, int32_t lo, int32_t hi) { return (uint8_t)clamp((int32_t)v + e, lo, hi); }

static void idm_knob(uint32_t i, int32_t e)   /* K1..K4: whatever the page shows */
{
    track_t *k = &set.trk[set.sel];
    int32_t one = e > 0 ? 1 : -1;
    if (ui.ctx == CTX_HOME) {
        if (ui.page[CTX_HOME] == HP_MIXER) {
            uint32_t t = (set.sel / 4u) * 4u + i;
            set.trk[t].level = bump(set.trk[t].level, e * 4, 0, 127);
        } else if (i == 0u) {
            set.key = (uint8_t)(((int32_t)set.key + one + 12) % 12);
            ui.chord_key = 0;
        } else if (i == 1u)
            set.scale = (uint8_t)(((int32_t)set.scale + one + NSCALE) % NSCALE);
        else if (i == 2u)
            set.bpm = bump(set.bpm, e, 40, 200);
        else
            set.cutoff = bump(set.cutoff, e * 4, 0, 127);
    } else {
        step_t *s = &k->st[ui.cur];
        switch (ui.page[CTX_EDIT]) {
        case EP_STEPS:
            if (i == 0u)
                ui.cur = (uint8_t)((((int32_t)ui.cur + e) % (int32_t)k->len + (int32_t)k->len) % (int32_t)k->len);
            else if (i == 1u) {          /* COLOUR: the step's, and the brush the keys write with */
                if (!ROLE_POLY[set.sel])
                    break;
                k->brush = (uint8_t)(((int32_t)(s->on ? s->shape : k->brush) + one + NSHAPE) % NSHAPE);
                if (s->on)
                    s->shape = k->brush;
            } else if (i == 2u)
                s->voicing = (uint8_t)(((int32_t)s->voicing + one + NVOICING) % NVOICING);
            else
                s->gate = bump(s->gate, one, 1, NSTEP);
            break;
        case EP_SOUND:
            k->snd[i] = bump(k->snd[i], e * (i == 0u ? 8 : 3), 0, 127);
            break;
        case EP_SHAPE:
            k->snd[4u + i] = bump(k->snd[4u + i], e * 3, 0, 127);
            break;
        default:
            if (i == 0u) {
                k->len = bump(k->len, e, 1, NSTEP);
                if (ui.cur >= k->len)
                    ui.cur = 0;
            } else if (i == 1u)
                k->rate = bump(k->rate, one, 0, NRATE - 1);
            else if (i == 2u)
                k->oct = bump(k->oct, one, 1, 6);
            else
                k->send = bump(k->send, e * 4, 0, 127);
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
        if (!(keys & bit) || (ui.keys & bit) || w < 0)
            continue;
        if (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_MIXER) {   /* the mixer: white keys mute tracks */
            if (w < NTRACK) {
                set.trk[w].mute ^= 1u;
                if (set.trk[w].mute)
                    trk_release((uint32_t)w);
                set_dirty = 1;
            }
        } else if (ui.ctx == CTX_EDIT && ui.page[CTX_EDIT] == EP_STEPS) {
            idm_write_step(w);
            if (w < 15)
                idm_chord_key(k, w, touch_vel(k));
        } else if (w < 14)
            idm_chord_key(k, w, touch_vel(k));
        ui.redraw = 1;
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (k == B_PLAY) {
            if (!playing) {
                idm_play_from_top();
                playing = 1;
            } else
                idm_stop();
            clockin_stop();
            app_say(playing ? "PLAY" : "STOP", "");
        } else if (k == B_SAVE) {
            if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
                set_dirty = 0;
                app_say("SAVED", "");
            } else
                app_say("SAVE", "FAILED");
        } else if (k == B_EDIT || k == B_HOME) {
            ui.ctx = k == B_EDIT ? CTX_EDIT : CTX_HOME;
            ui.knob_last = -1;
            ui.redraw = 1;
            if (ann_on())
                ann_say(ui.ctx == CTX_EDIT ? ROLE[set.sel] : IDM_ROLE, 0, ANN_NOW);
        } else if (k == B_SEL && ui.ctx == CTX_EDIT && ui.page[CTX_EDIT] == EP_STEPS) {
            set.trk[set.sel].st[ui.cur].on = 0;
            set_dirty = 1;
            app_say("STEP", "CLEARED");
        } else if (k != B_SEL && k != B_OCTDN && k != B_OCTUP) {
            static const char *const NAME[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE",
                                                 "ARP", "SEQ", "PLAY", "REC", "OCT-", "OCT+"};
            app_say(NAME[k], "COMING");
        }
    }
    if ((e = plat_enc(EN_SELECT)) != 0) {   /* SELECT: the page */
        uint32_t n = ui.ctx == CTX_HOME ? NHOME : NEDIT;
        ui.page[ui.ctx] = (uint8_t)(((int32_t)ui.page[ui.ctx] + e % (int32_t)n + (int32_t)n) % (int32_t)n);
        ui.knob_last = -1;
        ui.redraw = 1;
        if (ann_on())
            ann_say(ui.ctx == CTX_HOME ? HOME_PAGE[ui.page[0]] : EDIT_PAGE[ui.page[1]], 0, ANN_NOW);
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
    if ((e = plat_enc(EN_PRESET)) != 0)
        app_say("PRESETS", "COMING");
    for (k = EN_K1; k <= EN_K4; k++)
        if ((e = plat_enc((int)k)) != 0)
            idm_knob(k - EN_K1, e);
    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1;
    ui.keys = keys;
    ui.btn = btn;
    plat_glow(1);
    {                                    /* LEDs: the mixer's live tracks on the white keys, else the keys held */
        uint32_t lk = keys;
        if (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_MIXER) {
            static const uint8_t WK[16] = PLAT_WHITE_KEYS;
            for (k = 0; k < NTRACK; k++)
                if (!set.trk[k].mute)
                    lk |= 1u << WK[k];
        }
        plat_leds(btn | (playing ? 1u << B_PLAY : 0u) | (set_dirty ? 1u << B_SAVE : 0u)
                      | (ui.ctx == CTX_EDIT ? 1u << B_EDIT : 1u << B_HOME),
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

static void idm_header(const char *left, const char *right_hint, uint32_t pi, uint32_t pn)
{
    char t[8];
    uint32_t i;
    (void)right_hint;
    ui_text(6, 6, 1, left, K_INK);
    for (i = 0; i < pn; i++)             /* the page dots */
        cv_rect(176 + 5 * (int32_t)i, 8, 3, 3, i == pi ? K_INK : K_DIM);
    ui_num(t, (int32_t)(idm_bpm() + 0.5f), 3);
    ui_text_r(234, 6, 1, t, playing ? K_AMBER : K_MID);
    if (ext_bpm > 0.0f)
        ui_text_r(234 - 22, 6, 1, "IN", K_AMBER);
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

static void st_mark(uint32_t t, int32_t y0, uint32_t at16, const step_t *s, int32_t x0, int32_t x1, uint16_t c)
{
    const int8_t *sh = SHAPE[ROLE_POLY[t] ? s->shape : 0];
    int32_t i, w = x1 - x0, d = s->deg;
    switch (t) {
    case T_BASS: {                       /* mass: a block, its height the pitch */
        int32_t h = 3 + d * 9 / 13;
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
        for (a = from - (from % (int32_t)r + (int32_t)r) % (int32_t)r; a <= to; a += (int32_t)r) {
            const step_t *s;
            int32_t x0, x1;
            uint16_t c;
            if (a < 0)
                continue;
            s = &k->st[((uint32_t)a / r) % k->len];
            if (!s->on)
                continue;
            x0 = ST_NOW + (int32_t)(((float)a - now) * (float)ST_PX);
            x1 = x0 + (int32_t)(s->gate * r) * ST_PX;
            c = k->mute ? K_DIM : (float)a + (float)(s->gate * r) <= now ? past
                : ((float)a <= now ? (trk_glow[i] > 0.4f ? K_INK : col) : col);
            if ((float)a <= now && (float)a + (float)(s->gate * r) > now && !k->mute) {
                st_mark(i, y0, (uint32_t)a, s, x0, ST_NOW, past);    /* split at the now line */
                st_mark(i, y0, (uint32_t)a, s, ST_NOW, x1, col);
            } else
                st_mark(i, y0, (uint32_t)a, s, x0, x1, c);
            if (i == T_LEAD && !k->mute && !set.trk[T_GHOST].mute) {   /* the ghost's echo, drawn in its layer */
                step_t g = *s;
                int32_t gy = ST_TOP + (int32_t)(NTRACK - 1u - T_GHOST) * ST_H;
                g.deg = (uint8_t)(s->deg + 2u > 13u ? 13u : s->deg + 2u);
                st_mark(T_GHOST, gy, (uint32_t)a, &g, x0 + (int32_t)GHOST_LATE * ST_PX,
                        x0 + (int32_t)(GHOST_LATE + 2u) * ST_PX,
                        (float)a + (float)GHOST_LATE + 2.0f <= now ? mix565(ROLE_COL_OF(T_GHOST), K_BG, 0.55f)
                                                                   : ROLE_COL_OF(T_GHOST));
            }
        }
        cv_rect(ST_X1, y0, 240 - ST_X1, ST_H, K_BG);
        ui_text(ST_X1 + 6, y0 + 9, 1, ROLE[i], sel ? K_INK : k->mute ? K_FAINT : K_DIM);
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
    const char *names[4] = {"KEY", "SCALE", "TEMPO", "FILTER"}, *vals[4] = {a, b, c, d};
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
            used |= 1u << (k->st[i].deg % 7u);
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
        ui_text(6 + ui_text_w(t, 1) + 8, 170, 1, ROLE_POLY[set.sel] ? SHAPE_NAME[k->brush] : "NOTES", K_MID);
    }
    sc_cpy(a, NOTE_NAME[set.key]);
    sc_cpy(b, SCALE_ABBR[set.scale]);
    ui_num(c, set.bpm, 3);
    ui_num(d, set.cutoff, 3);
    v[0] = (float)set.key / 11.0f;
    v[1] = (float)set.scale / (float)(NSCALE - 1);
    v[2] = ((float)set.bpm - 40.0f) / 160.0f;
    v[3] = (float)set.cutoff / 127.0f;
    idm_gauges(names, vals, v, col);
}

/* ---- HOME 3: the mixer: eight columns of dots, the bank of four K1..K4 turn bracketed ---- */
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
        ui_text_c(x, 38 + 10 * (int32_t)(i & 1u), 1, ROLE[i], K_DIM);
        for (d = 0; d < 16u; d++) {
            int on = (int32_t)d * 8 < (int32_t)k->level;
            ui_disc(x, 186 - 8 * (int32_t)d, 2, on ? (k->mute ? K_DIM : col) : K_FAINT);
        }
        if (k->mute)
            ui_text_c(x, 194, 1, "M", K_RED);
        else if (trk_glow[i] > 0.3f)
            ui_disc(x, 197, 2, K_INK);
        ui_num(v, k->level, 3);
        ui_text_c(x, 206, 1, v, lit ? K_AMBER : K_MID);
    }
    ui_brackets(2 + 120 * (int32_t)bank, 22, 116, 194, 6, K_CYAN_DIM);
    ui_text(6, 224, 1, "WHITE KEYS MUTE  K1-K4 LEVELS", K_DIM);
}

/* ---- EDIT 1: the steps: a column a step, its chord's notes as bars at their heights ---- */
static void idm_edit_steps(void)
{
    const track_t *k = &set.trk[set.sel];
    const step_t *cs = &k->st[ui.cur];
    uint16_t col = ROLE_COL_OF(set.sel);
    uint32_t i, r = RATE16[k->rate], play = playing && s16 ? ((s16 - 1u) / r) % k->len : 99u;
    char a[8], b[8], c[8], d[8], info[32];
    const char *names[4] = {"STEP", "COLOUR", "VOICING", "LENGTH"}, *vals[4] = {a, b, c, d};
    float v[4];
    static const char *const RNU[7] = {"I", "II", "III", "IV", "V", "VI", "VII"};
    if (cs->on) {
        sc_cpy(info, RNU[cs->deg % 7u]);
        if (cs->deg >= 7u)
            sc_cat(info, "'");
        sc_cat(info, "  ");
        sc_cat(info, ROLE_POLY[set.sel] ? SHAPE_NAME[cs->shape] : "NOTE");
    } else
        sc_cpy(info, "REST");
    ui_text(6, 24, 1, info, K_MID);
    ui_text_r(234, 24, 1, RATE_NAME[k->rate], K_DIM);
    for (i = 0; i < k->len; i++) {
        const step_t *s = &k->st[i];
        int32_t x = 8 + 14 * (int32_t)i, j;
        uint16_t edge = i == ui.cur ? K_INK : K_FAINT;
        if (i == play)
            cv_rect(x, 36, 12, 140, K_FAINT);
        cv_rect(x, 36, 12, 1, edge);
        cv_rect(x, 175, 12, 1, edge);
        cv_rect(x, 36, 1, 140, edge);
        cv_rect(x + 11, 36, 1, 140, edge);
        if (!s->on)
            continue;
        {
            const int8_t *sh = SHAPE[ROLE_POLY[set.sel] ? s->shape : 0];
            uint32_t g;
            for (j = 0; j < 4 && sh[j] != 99; j++)
                cv_rect(x + 2, 168 - ((int32_t)s->deg + sh[j]) * 6, 8, 3, i == play ? K_INK : col);
            for (g = 1; g < s->gate && i + g < k->len; g++)   /* the gate: a trace into the steps it holds */
                cv_rect(x + 14 * (int32_t)g, 170 - (int32_t)s->deg * 6, 12, 1, mix565(col, K_BG, 0.5f));
        }
        ui_num(a, s->deg % 7u + 1u, 1);
        ui_text_c(x + 6, 181, 1, a, i == ui.cur ? K_INK : K_MID);
    }
    ui_num(a, ui.cur + 1u, 2);
    sc_cpy(b, ROLE_POLY[set.sel] ? SHAPE_NAME[cs->on ? cs->shape : k->brush] : "NOTE");
    sc_cpy(c, VOICING_NAME[cs->voicing]);
    ui_num(d, cs->gate, 1);
    v[0] = (float)ui.cur / (float)(k->len > 1u ? k->len - 1u : 1u);
    v[1] = (float)(cs->on ? cs->shape : k->brush) / (float)(NSHAPE - 1);
    v[2] = (float)cs->voicing / (float)(NVOICING - 1);
    v[3] = (float)cs->gate / (float)NSTEP;
    idm_gauges(names, vals, v, col);
}

/* ---- EDIT 2, 3: the sound: its timbre as strata, the brightest (the attack) on top, falling as the index does ---- */
static void idm_timbre(int32_t y0, int32_t y1)
{
    const uint8_t *P = set.trk[set.sel].snd;
    float ratio = RATIO[P[SN_RATIO] >> 3], idx = (float)P[SN_INDEX] * (float)P[SN_INDEX] / (127.0f * 127.0f) * 5.0f;
    float fb = (float)P[SN_FEEDBK] * (float)P[SN_FEEDBK] / (127.0f * 127.0f) * 1.8f, fall = secs(P[SN_DECAY], 0.03f, 5.0f) * 0.6f;
    float ph = (float)(plat_ms() % 8000u) / 8000.0f;
    uint16_t col = ROLE_COL_OF(set.sel);
    uint32_t l, nl = 7;
    for (l = 0; l < nl; l++) {
        float tsec = (float)l * 0.25f, ienv = fm_exp2f(-tsec / fall * 1.4427f), prev = 0.0f;
        int32_t y = y0 + 8 + (int32_t)l * (y1 - y0 - 16) / (int32_t)(nl - 1u), x, ox = 0, oy = 0;
        uint16_t c = mix565(col, K_BG, (float)l / (float)nl * 0.8f);
        for (x = 0; x <= 224; x += 2) {
            float p = (float)x / 112.0f + ph, m, cc;
            m = dsp_sin(p * ratio + fb * prev);
            prev = m;
            cc = dsp_sin(p + idx * (0.25f + 0.75f * ienv) * m);
            if (x) 
                cv_line(ox, oy, 8 + x, y - (int32_t)(cc * 6.0f), c);
            ox = 8 + x;
            oy = y - (int32_t)(cc * 6.0f);
        }
    }
}

static void idm_edit_sound(int shape)
{
    const track_t *k = &set.trk[set.sel];
    char a[8], b[8], c[8], d[8];
    const char *vals[4] = {a, b, c, d}, *names[4];
    float v[4];
    uint32_t i, o = shape ? 4u : 0u;
    idm_timbre(26, 150);
    if (shape) {                         /* the envelope under it: attack, decay to the sustain, release */
        float at = secs(k->snd[SN_ATTACK], 0.0008f, 3.0f), dc = secs(k->snd[SN_DECAY], 0.03f, 6.0f) * 0.6f;
        float rl = secs(k->snd[SN_RELEASE], 0.01f, 6.0f) * 0.6f, su = (float)k->snd[SN_SUSTAIN] / 127.0f, tot;
        int32_t xa, xd, xs, xr, yb = 186, yt = 160;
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
        cv_rect(8, 172, 224, 1, K_FAINT);
        for (i = 1; i < SCOPE_N; i++)
            cv_line(7 + (int32_t)i, 172 - scope[i - 1] / 5, 8 + (int32_t)i, 172 - scope[i] / 5, ROLE_COL_OF(set.sel));
    }
    for (i = 0; i < 4u; i++) {
        names[i] = SND_NAME[o + i];
        v[i] = (float)k->snd[o + i] / 127.0f;
        ui_num((char *)vals[i], k->snd[o + i], 3);
    }
    if (!shape) {                        /* the ratio as itself */
        float r = RATIO[k->snd[SN_RATIO] >> 3];
        int32_t w = (int32_t)r, f = (int32_t)((r - (float)w) * 100.0f + 0.5f);
        ui_num(a, w, 1);
        sc_cat(a, ".");
        ui_num(a + sc_len(a), f, 2);
    }
    idm_gauges(names, vals, v, ROLE_COL_OF(set.sel));
}

/* ---- EDIT 4: the track: its length and step, its register, its space ---- */
static void idm_edit_track(void)
{
    const track_t *k = &set.trk[set.sel];
    uint16_t col = ROLE_COL_OF(set.sel);
    uint32_t i, r = RATE16[k->rate];
    char a[8], b[8], c[8], d[8], t[24];
    const char *names[4] = {"LENGTH", "RATE", "OCTAVE", "SPACE"}, *vals[4] = {a, b, c, d};
    float v[4];
    ui_num(a, k->len, 1);
    sc_cpy(t, a);
    sc_cat(t, " X ");
    sc_cat(t, RATE_NAME[k->rate]);
    ui_text(10, 32, 2, t, K_INK);
    for (i = 0; i < 64u; i++) {          /* four bars of 16ths: where the pattern starts again */
        int32_t x = 8 + 3 * (int32_t)i + 2 * (int32_t)(i / 16u);
        int start = i % (r * k->len) == 0u, step = i % r == 0u;
        cv_rect(x, start ? 66 : step ? 70 : 73, 2, start ? 14 : step ? 8 : 3, start ? col : step ? K_MID : K_DIM);
    }
    ui_text(8, 90, 1, "FOUR BARS: THE PATTERN COMES ROUND", K_DIM);
    for (i = 0; i < 6u; i++)             /* the register: the octaves, this track's lit */
        cv_rect(8 + 38 * (int32_t)i, 118, 34, 6, i + 1u == k->oct ? col : K_FAINT);
    ui_text(8, 130, 1, "C1", K_DIM);
    ui_text_r(232, 130, 1, "C7", K_DIM);
    {                                    /* the space: a send, its echoes fading */
        float s = (float)k->send / 127.0f;
        for (i = 0; i < 6u; i++) {
            int32_t h = (int32_t)(s * 24.0f * fm_exp2f(-(float)i * 0.6f));
            cv_rect(8 + 14 * (int32_t)i, 176 - h, 8, h > 0 ? h : 1, i ? mix565(col, K_BG, 0.15f * (float)i) : col);
        }
    }
    sc_cpy(b, RATE_NAME[k->rate]);
    ui_num(c, k->oct, 1);
    ui_num(d, k->send, 3);
    v[0] = (float)k->len / (float)NSTEP;
    v[1] = (float)k->rate / (float)(NRATE - 1);
    v[2] = (float)(k->oct - 1u) / 5.0f;
    v[3] = (float)k->send / 127.0f;
    idm_gauges(names, vals, v, col);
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

static void idm_screen(void)
{
    char t[24], kn[12];
    key_name(kn);
    if (ui.ctx == CTX_HOME) {
        sc_cpy(t, IDM_ROLE);
        sc_cat(t, "  ");
        sc_cat(t, ui.page[0] == HP_KEY ? "KEY" : ui.page[0] == HP_MIXER ? "MIXER" : kn);
        idm_header(t, "", ui.page[0], NHOME);
        if (ui.page[0] == HP_STRATA)
            idm_home_strata();
        else if (ui.page[0] == HP_KEY)
            idm_home_key();
        else
            idm_home_mixer();
    } else {
        trk_name(t, set.sel);
        sc_cat(t, "  ");
        sc_cat(t, EDIT_PAGE[ui.page[1]]);
        idm_header(t, "", ui.page[1], NEDIT);
        if (ui.page[1] == EP_STEPS)
            idm_edit_steps();
        else if (ui.page[1] == EP_TRACK)
            idm_edit_track();
        else
            idm_edit_sound(ui.page[1] == EP_SHAPE);
    }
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
    for (i = 0; i < NTRACK; i++)
        alive |= trk_glow[i] > 0.02f;
    if (now - ui.boot < SPLASH_MS + 100u || playing || alive || (ui.msg_until && now >= ui.msg_until)
        || (ui.ctx == CTX_EDIT && ui.page[1] != EP_STEPS && ui.page[1] != EP_TRACK))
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
int app_expect(const char *what, int *got)
{
    const track_t *k = &set.trk[set.sel];
    const step_t *s = &k->st[ui.cur];
    uint32_t i;
    if (!strcmp(what, "playing"))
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
    else if (!strcmp(what, "deg"))
        *got = s->deg;
    else if (!strcmp(what, "shape"))
        *got = s->shape;
    else if (!strcmp(what, "brush"))
        *got = k->brush;
    else if (!strcmp(what, "voicing"))
        *got = s->voicing;
    else if (!strcmp(what, "gate"))
        *got = s->gate;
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
