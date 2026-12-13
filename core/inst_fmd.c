/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* FM DRUM (0.19): a two-operator FM voice for percussion, every parameter its own (no presets inside): a carrier and
 * a modulator at a fractional ratio, the index with its own fall and floor, feedback, a pitch sweep; a band-passed
 * noise layer with its own fall; a click. Parallel mode mixes the two operators instead (two tones, a chord's worth).
 * Mono into its track's bus (PULSE pans it). The envelopes multiply a sample, the filter's coefficients are worked
 * out at the hit: the render is two sines, a filter tick when there's noise, and a few multiplies.
 * Its sixteen parameters, P[i] 0..127 (FMD_*): */
enum { FMD_TUNE, FMD_RATIO, FMD_FINE, FMD_INDEX, FMD_IDEC, FMD_ISUS, FMD_FB, FMD_MODE, FMD_SWEEP, FMD_STIME, FMD_DECAY,
       FMD_DRIVE, FMD_NOISE, FMD_NDEC, FMD_NTONE, FMD_CLICK, NFMD };
#define FMD_VOICES 16

static const float FMD_RATIOS[32] = {0.25f, 0.5f,  0.75f, 1.0f,  1.41f, 1.5f,  1.73f, 2.0f,  2.13f, 2.5f,  2.76f,
                                     3.0f,  3.14f, 3.5f,  3.53f, 4.0f,  4.17f, 4.5f,  5.0f,  5.41f, 6.0f,  6.5f,
                                     7.0f,  7.13f, 8.0f,  8.63f, 9.0f,  10.0f, 11.0f, 12.0f, 13.5f, 15.0f};

typedef struct {
    float pc, pm, prev;                  /* phases (turns); the modulator's last output (feedback) */
    float f, ratio, index, isus, fbk, sweep;   /* the carrier (cycles a sample), the knobs as the hit took them */
    float amp, ienv, penv, nenv, cenv;   /* the hit, the index, the sweep, the noise, the click */
    float ka, ki, kp, kn, kc;            /* their falls a sample */
    float noise, click, drive, vel;
    svf_c_t nc;                          /* the noise layer's band-pass */
    svf_t nf;
    uint32_t rng, age, stamp;
    uint8_t on, bus, parallel;
} fmd_voice_t;

static fmd_voice_t fmd_v[FMD_VOICES];
static uint32_t fmd_age;

static float fmd_secs(uint8_t p, float lo, float hi)   /* 0..127 to lo..hi seconds, exponentially */
{
    return lo * fm_exp2f((float)p / 127.0f * fm_log2f(hi / lo));
}

/* a hit: note, velocity 0..1, the sixteen parameters (the track's, a step's locks laid over). Any context but the
 * render. */
static void fmd_hit(int32_t note, float vel, const uint8_t *P)
{
    uint32_t i, pick = 0, oldest = 0xFFFFFFFFu;
    fmd_voice_t *v;
    float f0;
    for (i = 0; i < FMD_VOICES; i++) {
        if (!fmd_v[i].on) {
            pick = i;
            break;
        }
        if (fmd_v[i].age < oldest) {
            oldest = fmd_v[i].age;
            pick = i;
        }
    }
    v = &fmd_v[pick];
    v->on = 0;
    v->pc = v->pm = v->prev = 0.0f;
    v->nf.ic1 = v->nf.ic2 = 0.0f;
    f0 = 440.0f * fm_exp2f(((float)note + ((float)P[FMD_TUNE] - 64.0f) * 0.1875f - 69.0f) / 12.0f);   /* +-12 st */
    v->f = f0 / 44100.0f;
    v->ratio = FMD_RATIOS[P[FMD_RATIO] >> 2] * (1.0f + ((float)P[FMD_FINE] - 64.0f) / 64.0f * 0.05f);   /* +-5 % */
    v->index = (float)P[FMD_INDEX] / 127.0f * 8.0f * 0.16f;   /* (in turns: dsp_sin's) */
    v->isus = (float)P[FMD_ISUS] / 127.0f;
    v->fbk = (float)P[FMD_FB] / 127.0f * 1.5f * 0.16f;
    v->parallel = P[FMD_MODE] >= 64u;
    v->sweep = fm_exp2f((float)P[FMD_SWEEP] / 127.0f * 36.0f / 12.0f) - 1.0f;   /* 0 .. 3 octaves above */
    v->ka = fm_expf(-6.9f / (fmd_secs(P[FMD_DECAY], 0.01f, 3.0f) * 44100.0f));   /* to -60 dB in DECAY */
    v->ki = fm_expf(-1.0f / (fmd_secs(P[FMD_IDEC], 0.002f, 1.0f) * 44100.0f));
    v->kp = fm_expf(-1.0f / (fmd_secs(P[FMD_STIME], 0.003f, 0.15f) * 44100.0f));
    v->noise = (float)P[FMD_NOISE] / 127.0f * 1.5f;
    v->kn = fm_expf(-1.0f / (fmd_secs(P[FMD_NDEC], 0.002f, 0.3f) * 44100.0f));
    v->nc = svf_coef(svf_g(300.0f * fm_exp2f((float)P[FMD_NTONE] / 127.0f * 5.32f)), 1.0f);   /* 300 Hz .. 12 kHz */
    v->click = (float)P[FMD_CLICK] / 127.0f * 0.6f;
    v->kc = 0.9813f;                     /* (1.2 ms) */
    v->drive = (float)P[FMD_DRIVE] / 127.0f;
    v->amp = v->ienv = v->penv = v->nenv = v->cenv = 1.0f;
    v->vel = vel * 0.5f;
    v->rng = 0x9E3779B9u * (++fmd_age);
    v->age = fmd_age;
    v->bus = dsp_bus < DSP_NBUS ? dsp_bus : 0u;
    v->stamp = dsp_stamp;
    v->on = 1;
    inst_hits++;
}

static void fmd_render(float *l0, float *r0, uint32_t n)   /* each voice into its bus (bus_l, bus_r): mono */
{
    float level = 0.0f;
    uint32_t i, j;
    (void)l0;
    (void)r0;
    for (j = 0; j < FMD_VOICES; j++) {
        fmd_voice_t *v = &fmd_v[j];
        float *l, *r, dg;
        if (!v->on)
            continue;
        dsp_cost_to(v->bus);   /* (0.32: the CPU monitor) */
        l = bus_l[v->bus];
        r = bus_r[v->bus];
        dg = 1.0f + v->drive * 5.0f;
        if (v->ienv < 1e-5f)             /* (the falls that have ended: 0, not ever-smaller numbers) */
            v->ienv = 0.0f;
        if (v->penv < 1e-5f)
            v->penv = 0.0f;
        if (v->nenv < 1e-5f)
            v->nenv = 0.0f;
        if (v->cenv < 1e-5f)
            v->cenv = 0.0f;
        for (i = 0; i < n; i++) {
            float f = v->f * (1.0f + v->sweep * v->penv), idx = v->index * (v->isus + (1.0f - v->isus) * v->ienv);
            float m = dsp_sin(v->pm + v->fbk * v->prev), x;
            v->prev = m;
            x = v->parallel ? 0.6f * dsp_sin(v->pc) + idx * 0.94f * m : dsp_sin(v->pc + idx * m);
            x *= v->amp;
            if (v->noise > 0.0f || v->click > 0.0f) {
                float nz;
                v->rng = v->rng * 1664525u + 1013904223u;
                nz = (float)(int32_t)v->rng * (1.0f / 2147483648.0f);
                if (v->noise > 0.0f) {
                    x += svf_tick(&v->nf, nz, &v->nc).bp * 1.6f * v->noise * v->nenv;
                    v->nenv *= v->kn;
                }
                x += nz * v->click * v->cenv;
                v->cenv *= v->kc;
            }
            if (v->drive > 0.0f) {       /* a soft clip (tanh's Pade, flat past 3) */
                float y = fm_clampf(x * dg, -3.0f, 3.0f);
                x = y * (27.0f + y * y) / (27.0f + 9.0f * y * y) / (1.0f + v->drive * 1.5f);
            }
            x *= v->vel;
            l[i] += x;
            r[i] += x;
            v->pc += f;
            v->pm += f * v->ratio;
            v->pc -= fm_floorf(v->pc);
            v->pm -= fm_floorf(v->pm);
            v->amp *= v->ka;
            v->ienv *= v->ki;
            v->penv *= v->kp;
        }
        level += v->amp * v->vel;
        if (v->amp < 0.001f && v->nenv * v->noise < 0.001f)   /* -60 dB, and its noise: done */
            v->on = 0;
    }
    inst_level[I_FMD] = level;
}

static void fmd_choke(uint32_t bus, uint32_t before)   /* a track's older voices out in ~10 ms (bank_choke) */
{
    uint32_t j;
    for (j = 0; j < FMD_VOICES; j++) {
        fmd_voice_t *v = &fmd_v[j];
        if (v->on && v->bus == bus && v->stamp < before) {
            v->ka = fm_minf(v->ka, 0.985f);
            v->kn = fm_minf(v->kn, 0.985f);
        }
    }
}
