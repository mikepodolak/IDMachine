/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Mike Podolak
 * SHARD: an IDM percussion engine, eight synthesis families of one-shot hits.
 *
 * Written against Felucca-Engines' interface (felucca_engine.h, dsp.c) only, so it builds into Felucca and into
 * the standalone renderer (tools/shard/render.c). Fixed point, no floats, no allocation.
 *
 * FAM picks the family; the other seven knobs are shared, each family reading them its own way:
 *   METL  two inharmonic FM pairs (RAT: the modulator ratio, TONE: the index, which decays faster than the hit)
 *   RING  two sines ring-modulated (RAT: the second's ratio), TONE mixes in a noise strike
 *   FOLD  a sine through a sine wavefolder, TONE: the fold depth (it opens on the strike and closes as it decays)
 *   LZR   a saw diving in pitch through a resonant low-pass (TONE: resonance), the "laser"
 *   TICK  three modal partials (RAT: their spread), the upper ones decaying faster, and a click
 *   GLCH  an FM tone sampled and held at a rate that jumps at random (RAT: the jump rate, TONE: how far)
 *   BRST  noise bursts through a resonant band-pass at the key (RAT: one to four bursts, a clap; TONE: resonance)
 *   SUB   a sine kick: pitch drop and a click (TONE: the click)
 * PTCH / SWP: the pitch envelope's depth (0..48 semitones above the key, falling to it) and its speed.
 * DEC: the hit's decay, 2 ms .. 2.5 s (time constant). CRSH: sample hold and fewer bits. DRV: drive into a soft clip.
 *
 * One-shot (engine_t.oneshot): the hit is the envelope, its own amp hook ends the voice at -84 dB.
 * State: s[0] the amplitude (Q24), s[1] the pitch offset (1/16 semitone, Q8), s[2] the random generator, s[3] the
 * held sample, s[4] s[5] the filter (METL: s[4] its second carrier's phase), s[6] a fast envelope (Q15), s[7] a sample counter (hold, bursts, jumps);
 * ph[0..2] the oscillator phases. */
static const char *const N_SHARD_FAM[] = {"METL", "RING", "FOLD", "LZR", "TICK", "GLCH", "BRST", "SUB"};
enum { SH_METL, SH_RING, SH_FOLD, SH_LZR, SH_TICK, SH_GLCH, SH_BRST, SH_SUB };

/* decay a control block (CTL samples at 44.1 kHz), Q16: time constant 2 ms .. 2.5 s, exponential over 0..127 */
static const uint16_t SHARD_DEC[128] = {
    45595, 46507, 47386, 48232, 49047, 49829, 50580, 51301, 51991, 52653, 53286, 53891, 54470, 55023, 55551, 56054,
    56535, 56992, 57429, 57844, 58240, 58617, 58975, 59315, 59639, 59947, 60240, 60517, 60781, 61032, 61269, 61495,
    61709, 61912, 62105, 62287, 62461, 62625, 62780, 62928, 63067, 63200, 63325, 63444, 63556, 63663, 63764, 63859,
    63950, 64035, 64116, 64193, 64266, 64334, 64399, 64461, 64519, 64574, 64627, 64676, 64723, 64767, 64808, 64848,
    64885, 64921, 64954, 64986, 65016, 65044, 65071, 65096, 65120, 65143, 65164, 65184, 65204, 65222, 65239, 65255,
    65270, 65285, 65298, 65311, 65324, 65335, 65346, 65357, 65366, 65376, 65384, 65393, 65400, 65408, 65415, 65421,
    65428, 65434, 65439, 65444, 65449, 65454, 65459, 65463, 65467, 65471, 65474, 65478, 65481, 65484, 65487, 65489,
    65492, 65494, 65497, 65499, 65501, 65503, 65504, 65506, 65508, 65509, 65511, 65512, 65513, 65515, 65516, 65517,
};

/* RAT: sixteen frequency ratios, Q8, mostly inharmonic (metal, bells, glass) */
static const uint16_t SHARD_RATIO[16] = {
    128, 256, 361, 443, 512, 628, 707, 804, 896, 1005, 1180, 1386, 1592, 1874, 2210, 2741,
};

#define SHARD_CUT_C4 13901       /* the SVF cutoff (0..127 << 8) of A4's pitch, see shard_cut */
static int32_t shard_cut(int32_t pitch16)   /* the cutoff units of a pitch: 299 a semitone (gen_engine_tables.py) */
{
    return clamp(SHARD_CUT_C4 + (((pitch16 - 69 * 16) * 299) >> 4), 0, 127 << 8);
}

static uint32_t shard_inc(int32_t pitch16) { return pitch_inc((uint32_t)clamp(pitch16, 0, 2047)); }
static uint32_t shard_mul(uint32_t inc, uint32_t q8) { return (inc >> 8) * q8; }

/* the band-pass output of the trapezoidal SVF (dsp.c tsvf_lp's integrators) */
static int32_t shard_bp(const tsvf_t *c, int32_t in, int32_t *ic1, int32_t *ic2)
{
    int32_t v3 = in - *ic2;
    int32_t v1 = (c->a1 * *ic1 + c->a2 * v3) >> 13;
    int32_t v2 = *ic2 + ((c->a2 * *ic1 + c->a3 * v3) >> 13);
    *ic1 = clamp(2 * v1 - *ic1, -150000, 150000);
    *ic2 = clamp(2 * v2 - *ic2, -150000, 150000);
    return v1;
}

static void shard_note_on(track_t *t, voice_t *v)
{
    uint32_t seed = (v->age + 1u) * 0x9E3779B9u ^ (uint32_t)v->note * 0x85EBCA6Bu;
    int32_t fam = t->p[P_E0] & 7, depth = t->p[P_E1];
    if (fam == SH_LZR)
        depth += 32;                                 /* the laser always dives */
    v->s[0] = 1 << 24;
    v->s[1] = shl(depth * 6, 8);                     /* PTCH 127: 48 semitones (762 sixteenths) */
    v->s[2] = (int32_t)(seed ? seed : 1u);
    v->s[3] = v->s[4] = v->s[5] = 0;
    v->s[6] = 32767;
    v->s[7] = 0;
    v->ph[0] = v->ph[1] = v->ph[2] = 0;
}

static int32_t shard_amp(track_t *t, voice_t *v, int32_t adsr)
{
    int32_t dec = clamp(t->p[P_E3], 0, 127), fam = t->p[P_E0] & 7, fdec;
    (void)adsr;
    if (!v->active)
        return 0;
    v->s[0] = mulq16(v->s[0], SHARD_DEC[dec]);
    /* the fast envelope (index, fold, click, partials): a third of the decay */
    fdec = clamp(dec - 40, 0, 127);
    v->s[6] = mulq16(v->s[6], SHARD_DEC[fam == SH_SUB ? 4 : fdec]);
    /* the pitch envelope: SWP 0 slow (~400 ms) .. 127 fast (~2 ms) */
    v->s[1] = mulq16(v->s[1], SHARD_DEC[127 - clamp(t->p[P_E2], 0, 127) * 85 / 127]);
    if (v->s[0] < (1 << 24) / 16000) {               /* -84 dB: done */
        v->active = v->gate = 0;
        v->stage = 0;
        v->env = 0;
        return 0;
    }
    v->env = 1 << 24;
    return v->s[0] >> 9;                             /* Q15 */
}

static void shard_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t fam = (uint32_t)p[P_E0] & 7u, i;
    int32_t tone = p[P_E4], crsh = p[P_E6], drv = p[P_E7], fe = v->s[6];
    uint32_t ratio = SHARD_RATIO[((uint32_t)p[P_E5] >> 3) & 15u];
    int32_t pitch16 = m->pitch16 + (v->s[1] >> 8);
    uint32_t inc = shard_inc(pitch16), inc1 = shard_mul(inc, ratio);
    uint32_t ph0 = v->ph[0], ph1 = v->ph[1], ph2 = v->ph[2], cnt = (uint32_t)v->s[7];
    int32_t rng = v->s[2], held = v->s[3], ic1 = v->s[4], ic2 = v->s[5];
    int32_t idx = (tone * fe) >> 15;                 /* 0..127, decaying with the fast envelope */
    int32_t gain = 32768 + drv * 768;                /* DRV: x1 .. x4 into the clip, Q15 */
    uint32_t hold = crsh ? 1u + (uint32_t)crsh / 6u : 1u, bits = (uint32_t)crsh / 16u;
    tsvf_t c = {0, 0, 0};
    if (fam == SH_LZR)
        tsvf_coef(&c, shard_cut(pitch16 + 24 * 16) + ((fe * 40) >> 7), tone);
    else if (fam == SH_BRST)
        tsvf_coef(&c, shard_cut(pitch16 + 12 * 16), 40 + (tone * 87 >> 7));
    for (i = 0; i < n; i++) {
        int32_t y = 0;
        switch (fam) {
        case SH_METL: {                              /* two FM pairs, carriers 1 : 1.483 (its phase in ic1) */
            int32_t m1 = sine_i(ph1), m2 = sine_i(ph2);
            uint32_t pm = (uint32_t)mul_wrap(m1, idx << 8), pm2 = (uint32_t)mul_wrap(m2, idx << 7);
            y = (sine_i(ph0 + pm) + sine_i((uint32_t)ic1 + pm2)) >> 1;
            ph0 += inc;
            ic1 = (int32_t)((uint32_t)ic1 + shard_mul(inc, 380));
            ph1 += inc1;
            ph2 += shard_mul(inc1, 435);             /* the second modulator: 1.7 x */
            break;
        }
        case SH_RING: {
            int32_t nz = (int32_t)(noise32(&rng) >> 17) - 16384;
            y = (sine_i(ph0) * sine_i(ph1)) >> 15;
            y += (((nz * tone) >> 7) * fe) >> 15;
            ph0 += inc;
            ph1 += inc1;
            break;
        }
        case SH_FOLD: {                              /* sine folder: sin(x * depth) */
            int32_t x = sine_i(ph0), d = 1 + ((idx * 12) >> 7);   /* 1 .. 13 folds */
            y = sine_i((uint32_t)mul_wrap(x, d << 16));
            ph0 += inc;
            break;
        }
        case SH_LZR:
            y = tsvf_lp(&c, osc_saw(ph0, inc) >> 1, &ic1, &ic2);
            ph0 += inc;
            break;
        case SH_TICK: {                              /* partials 1, r, r * 1.483: amplitudes fe, fe^2 */
            int32_t f2 = (fe * fe) >> 15;
            y = (sine_i(ph0) >> 1) + ((sine_i(ph1) * fe) >> 16) + ((sine_i(ph2) * f2) >> 16);
            if (cnt < 48u)                           /* the click: 1 ms of noise */
                y += (int32_t)(noise32(&rng) >> 17) - 16384;
            ph0 += inc;
            ph1 += inc1;
            ph2 += shard_mul(inc1, 380);
            break;
        }
        case SH_GLCH: {                              /* an FM tone held at a rate that jumps */
            if (!(cnt & 255u) && (int32_t)(noise32(&rng) & 127u) < (int32_t)(p[P_E5] >> 1))
                ph2 = 1u + (noise32(&rng) % (2u + (uint32_t)tone));   /* new hold length, 1 .. TONE + 2 samples */
            if (!ph2)
                ph2 = 1;
            if (cnt % ph2 == 0u)
                held = sine_i(ph0 + (uint32_t)mul_wrap(sine_i(ph1), 96 << 8));
            y = held;
            ph0 += inc;
            ph1 += inc1;
            break;
        }
        case SH_BRST: {                              /* 1..4 bursts 11 ms apart (a clap), then the tail */
            uint32_t nb = 1u + (((uint32_t)p[P_E5]) >> 5), b = cnt / 485u;
            int32_t nz = (int32_t)(noise32(&rng) >> 16) - 32768, e = 32767;
            if (b < nb)
                e = 32767 - (int32_t)((cnt % 485u) * 60u);
            else
                e = 8000;
            y = shard_bp(&c, (nz * e) >> 15, &ic1, &ic2) * 5;   /* the band takes most of the noise */
            y = clamp(y, -32767, 32767);
            break;
        }
        default: {                                   /* SUB */
            y = sine_i(ph0);
            if (cnt < 96u)
                y += (((int32_t)(noise32(&rng) >> 17) - 16384) * tone) >> 7;
            ph0 += inc;
            break;
        }
        }
        cnt++;
        y = clamp(y, -32767, 32767);
        if (crsh) {                                  /* hold and fewer bits */
            if (cnt % hold == 0u)
                held = y & ~((1 << (bits + 4)) - 1);
            if (fam != SH_GLCH)
                y = held;
        }
        if (drv)
            y = softclip(mulq15(y, gain));    /* |y| < 2^15, gain < 2^17 */
        out[i] += voice_amp(y, m, i);
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->ph[2] = ph2;
    v->s[2] = rng;
    v->s[3] = held;
    v->s[4] = ic1;
    v->s[5] = ic2;
    v->s[7] = (int32_t)cnt;
}

/* {FAM, PTCH, SWP, DEC, TONE, RAT, CRSH, DRV} */
static const preset_t SHARD_PRESETS[] = {
    {"GANTZ", {SH_METL, 8, 110, 38, 100, 72, 0, 30}, {0, 0, 127, 0}, 0, 0, FX(0, 0, 20, 25), PAT(0)},
    {"SPLINTER", {SH_FOLD, 30, 100, 30, 127, 0, 0, 20}, {0, 0, 127, 0}, 0, 0, FX(0, 0, 0, 10), PAT(0)},
    {"LASER", {SH_LZR, 60, 70, 40, 90, 0, 0, 10}, {0, 0, 127, 0}, 0, 0, FX(0, 0, 30, 20), PAT(0)},
    {"TICKER", {SH_TICK, 0, 100, 22, 90, 88, 0, 0}, {0, 0, 127, 0}, 0, 0, FX(0, 0, 0, 30), PAT(0)},
    {"BITROT", {SH_GLCH, 0, 100, 50, 40, 90, 70, 0}, {0, 0, 127, 0}, 0, 0, FX(0, 0, 20, 10), PAT(0)},
    {"CLAPS", {SH_BRST, 0, 100, 34, 60, 100, 0, 15}, {0, 0, 127, 0}, 0, 0, FX(0, 0, 0, 30), PAT(0)},
    {"RINGOUT", {SH_RING, 12, 90, 55, 60, 50, 0, 0}, {0, 0, 127, 0}, 0, 0, FX(0, 0, 30, 40), PAT(0)},
    {"THUMP", {SH_SUB, 36, 96, 56, 70, 0, 0, 40}, {0, 0, 127, 0}, 0, 0, FX(0, 0, 0, 0), PAT(0)},
};

static const engine_t ENG_SHARD = {
    .name = "SHARD",
    .page_title = {"HIT", "DIRT"},
    .edit = {
        {"FAM", F_ENUM, 0, 7, 0, N_SHARD_FAM, 0},
        {"PTCH", F_PCT, 0, 127, 10, 0, 0},
        {"SWP", F_PCT, 0, 127, 100, 0, 0},
        {"DEC", F_PCT, 0, 127, 40, 0, 0},
        {"TONE", F_PCT, 0, 127, 64, 0, 0},
        {"RAT", F_PCT, 0, 127, 64, 0, 0},
        {"CRSH", F_PCT, 0, 127, 0, 0, 0},
        {"DRV", F_PCT, 0, 127, 0, 0, 0},
    },
    .presets = SHARD_PRESETS,
    .npresets = NELEM(SHARD_PRESETS),
    .knob = {P_E0, P_E3, P_E4, P_E5},
    .oneshot = 1,
    .note_on = shard_note_on,
    .render = shard_render,
    .amp = shard_amp,
};
