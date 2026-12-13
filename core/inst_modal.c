/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* MODAL: struck objects. Four resonant modes, tuned in the ratios of a real material, rung by a strike: a click, or a
 * short burst of noise (a softer mallet, a scrape). Higher modes die sooner, as in wood and metal.
 *   MATERIAL  the mode ratios: MEMBRANE (drums), BAR (wood, marimba), STRING, BELL, GLASS
 *   TONE      how loud the upper modes ring: dark .. bright
 *   DECAY     the ring's length, 10 ms .. 3 s
 *   STRIKE    a click .. a burst of noise
 * Hidden: h0 stretches the ratios (more inharmonic), h1 the upper modes die sooner still, h2 the pitch drops after
 * the strike (a tabla's bend), h3 the modes spread in stereo. */
#define MODAL_VOICES 4
#define MODAL_MODES 4

static const float MODAL_RATIO[5][MODAL_MODES] = {
    {1.0f, 1.59f, 2.14f, 2.65f},   /* MEMBRANE */
    {1.0f, 2.76f, 5.40f, 8.93f},   /* BAR */
    {1.0f, 2.0f, 3.01f, 4.03f},    /* STRING */
    {1.0f, 1.19f, 1.56f, 2.51f},   /* BELL (a minor third, a fifth) */
    {1.0f, 2.32f, 4.25f, 6.63f},   /* GLASS */
};
static const char *const MODAL_NAME[5] = {"MEMBRANE", "BAR", "STRING", "BELL", "GLASS"};

typedef struct {
    float y1[MODAL_MODES], y2[MODAL_MODES], w[MODAL_MODES], rr[MODAL_MODES], amp[MODAL_MODES], pan[MODAL_MODES];
    float f, bend, benv, kb, nenv, kn, nmix, lp, bright, vel, env;
    uint32_t noise, age, t;
    uint8_t on, bus;
    uint32_t stamp;
} modal_voice_t;
static modal_voice_t modal_v[MODAL_VOICES];
static uint32_t modal_age;

static void modal_hit(int32_t note, float vel, const float *p, const float *h)
{
    uint32_t i, pick = 0, oldest = 0xFFFFFFFFu, m;
    modal_voice_t *v;
    float secs, tilt, sum = 0.0f;
    const float *ratio;
    if (!h)
        h = DSP_ZERO4;
    for (i = 0; i < MODAL_VOICES; i++) {
        if (!modal_v[i].on) {
            pick = i;
            break;
        }
        if (modal_v[i].age < oldest) {
            oldest = modal_v[i].age;
            pick = i;
        }
    }
    v = &modal_v[pick];
    v->on = 0;
    ratio = MODAL_RATIO[(int32_t)(fm_clampf(p[0], 0.0f, 1.0f) * 4.99f)];
    v->f = dsp_note_f((float)note) / SR;
    secs = 0.01f * fm_exp2f(p[2] * 8.2f);
    tilt = 0.25f + 0.7f * p[1];
    for (m = 0; m < MODAL_MODES; m++) {
        float rt = ratio[m] * (1.0f + 0.15f * h[0] * (ratio[m] - 1.0f));   /* stretched */
        float ms = secs / (1.0f + (0.6f + 2.5f * h[1]) * (float)m);
        v->w[m] = v->f * rt;
        v->rr[m] = fm_expf(-1.0f / (ms * SR));
        v->amp[m] = v->w[m] < 0.45f ? 1.0f : 0.0f;
        if (m)
            v->amp[m] *= tilt * (m == 1u ? 1.0f : tilt);
        sum += v->amp[m];
        v->pan[m] = 0.5f + (m & 1u ? 0.5f : -0.5f) * h[3] * 0.9f;
        v->y1[m] = v->y2[m] = 0.0f;
    }
    for (m = 0; m < MODAL_MODES; m++)
        v->amp[m] /= sum > 0.0f ? sum : 1.0f;
    v->bend = h[2] * 0.6f;
    v->benv = 1.0f;
    v->kb = dsp_fall(0.05f);
    v->nmix = p[3];
    v->nenv = 1.0f;
    v->kn = dsp_fall(0.0006f + 0.009f * p[3]);
    v->bright = 0.15f + 0.8f * p[1];
    v->lp = 0.0f;
    v->vel = vel;
    v->env = 1.0f;
    v->t = 0;
    v->noise = 0x1B873593u * (++modal_age);
    v->age = modal_age;
    v->on = 1;
    v->bus = dsp_bus < DSP_NBUS ? dsp_bus : 0u;
    v->stamp = dsp_stamp;
    inst_hits++;
}

static void modal_render(float *l0, float *r0, uint32_t n)   /* each voice into its bus (bus_l, bus_r) */
{
    (void)l0;
    (void)r0;
    float level = 0.0f;
    uint32_t i, j, m;
    for (j = 0; j < MODAL_VOICES; j++) {
        modal_voice_t *v = &modal_v[j];
        float c[MODAL_MODES], g[MODAL_MODES], r2[MODAL_MODES], mx = 0.0f;
        if (!v->on)
            continue;
        dsp_cost_to(v->bus);   /* (0.32: the CPU monitor) */
        float *l = bus_l[v->bus], *r = bus_r[v->bus];
        for (m = 0; m < MODAL_MODES; m++) {      /* the coefficients, once a block (the bend moves them) */
            float w = fm_minf(v->w[m] * (1.0f + v->bend * v->benv), 0.45f);
            c[m] = 2.0f * v->rr[m] * fm_sin_turns(w + 0.25f);
            r2[m] = v->rr[m] * v->rr[m];
            g[m] = fm_sin_turns(w) * v->amp[m] * 2.2f;   /* sin(w): a ring of ~1 for a unit strike */
        }
        for (i = 0; i < n; i++) {
            float x, sl = 0.0f, sr = 0.0f;
            x = (v->t == 0u ? 1.0f - v->nmix * 0.7f : 0.0f) + v->nmix * v->nenv * dsp_noise(&v->noise) * 0.35f;
            v->lp += (x - v->lp) * v->bright;            /* TONE also softens the strike */
            x = v->lp;
            for (m = 0; m < MODAL_MODES; m++) {
                float y = c[m] * v->y1[m] - r2[m] * v->y2[m] + g[m] * x;
                v->y2[m] = v->y1[m];
                v->y1[m] = y;
                sl += y * (1.0f - v->pan[m]);
                sr += y * v->pan[m];
            }
            l[i] += sl * v->vel * 0.9f;
            r[i] += sr * v->vel * 0.9f;
            v->nenv *= v->kn;
            v->benv *= v->kb;
            v->t++;
        }
        for (m = 0; m < MODAL_MODES; m++) {
            float a = v->y1[m] < 0.0f ? -v->y1[m] : v->y1[m], b = v->y2[m] < 0.0f ? -v->y2[m] : v->y2[m];
            mx += a > b ? a : b;
        }
        v->env = mx;
        level += fm_minf(mx * 2.0f, 1.0f) * v->vel;
        if (v->t > 2000u && mx < 0.0003f)
            v->on = 0;
    }
    inst_level[I_MODAL] = level;
}

/* a track's older voices, faded out in about 10 ms: the voices on bus started before stamp (bank_choke) */
static void modal_choke(uint32_t bus, uint32_t before)
{
    uint32_t j;
    for (j = 0; j < MODAL_VOICES; j++) {
        modal_voice_t *v = &modal_v[j];
        if (!v->on || v->bus != bus || v->stamp >= before)
            continue;
        {
            uint32_t m;
            for (m = 0; m < MODAL_MODES; m++)
                v->rr[m] = fm_minf(v->rr[m], 0.985f);
        }
    }
}
