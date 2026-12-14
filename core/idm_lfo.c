/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine's LFOs, shared by PULSE and SCAPE (each includes this after dsp.h and fastmath.h, with SR defined): one
 * LFO's state and its generator. What an LFO points at, and how many a track has, is each instrument's own.
 *
 * RATE: -4..5 synced, 16 bars to 1/32 (a power of two of the bar: 0 a bar); 6..15 free, LFO_HZ. MODE: FREE runs on
 * (synced and free-running: locked to the bar while playing), RETRIG starts again at each hit, ONCE runs one turn and
 * stays there. The random shapes (S+H, DRIFT) take a new value at each turn. */
enum { LS_SINE, LS_TRI, LS_SAWUP, LS_SAWDN, LS_SQUARE, LS_SH, LS_DRIFT, NSHAPE };
enum { LM_FREE, LM_RETRIG, LM_ONCE, NLMODE };
#define LFO_RATE_MIN (-4)
#define LFO_RATE_MAX 15

typedef struct {
    float ph;                            /* the turn, 0..1 */
    float out;                           /* the output, -depth..depth (a full depth: -1..1) */
    float a, b;                          /* the random shapes: the last value and the next */
} idm_lfo_t;

static uint32_t lfo_seed = 0x6C8E9CF5u;
static const float LFO_HZ[10] = {0.1f, 0.2f, 0.5f, 1.0f, 2.0f, 3.0f, 5.0f, 8.0f, 12.0f, 20.0f};

static float lfo_rnd(void)           /* -1..1 */
{
    lfo_seed = lfo_seed * 1664525u + 1013904223u;
    return (float)(int32_t)lfo_seed * (1.0f / 2147483648.0f);
}

/* the shape at turn ph (a, b: the random shapes' last and next values) */
static float lfo_shape(uint32_t shape, float ph, float a, float b)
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
        return b;
    case LS_DRIFT:                       /* from the last random value to the next, smoothly */
        return a + (b - a) * (0.5f - 0.5f * dsp_sin(ph * 0.5f + 0.25f));
    default:
        return dsp_sin(ph);
    }
}

/* an LFO on by n samples (n 0: as it stands): its turn, a new random value at each turn, its output. bpm the tempo;
 * playing, bar_n (bars since PLAY, from 1) and bar_frac (0..1 within the bar) lock a synced FREE LFO to the bar */
static void lfo_advance(idm_lfo_t *l, int32_t rate, uint32_t mode, uint32_t shape, int32_t depth, uint32_t n, float bpm,
                        int playing, uint32_t bar_n, float bar_frac)
{
    float ph = l->ph, was = ph;
    if (rate <= 5 && mode == LM_FREE) {  /* synced, free-running: locked to the bar */
        float bars = fm_exp2f((float)-rate);
        ph = playing ? ((float)bar_n - 1.0f + bar_frac + (float)n * bpm / (SR * 240.0f)) / bars : ph;
        /* (where the bar will be at the chunk's end: a hit on the downbeat hears the new half of a square) */
        ph -= fm_floorf(ph);
    } else if (n) {
        float hz = rate <= 5 ? bpm / 240.0f / fm_exp2f((float)-rate) : LFO_HZ[clamp(rate - 6, 0, 9)];
        ph += hz * (float)n / SR;
        if (mode == LM_ONCE && ph >= 1.0f)
            ph = 0.9999f;                /* ONCE: ends where it ends */
        ph -= fm_floorf(ph);
    }
    if (ph < was) {                      /* a new turn: the random shapes' next value */
        l->a = l->b;
        l->b = lfo_rnd();
    }
    l->ph = ph;
    l->out = lfo_shape(shape, ph, l->a, l->b) * (float)depth / 63.0f;
}

static void lfo_restart(idm_lfo_t *l)   /* a hit on a RETRIG or ONCE LFO: from the start, a new random value */
{
    l->ph = 0.0f;
    l->a = l->b;
    l->b = lfo_rnd();
}
