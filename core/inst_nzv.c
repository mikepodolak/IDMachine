/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* NOISE (0.19): the noise voice: a source (white; a short-loop LFSR clocked at the pitch, gritty and pitched; six
 * squares at the 808's cymbal ratios, a metal that isn't a bell; crackle, sparse impulses) through a resonant filter
 * (band, high or low) whose cutoff sweeps, an attack and a fall. Mono into its track's bus. The sweep moves the
 * cutoff once a block (32 samples, 0.7 ms): one filter's coefficients a block, not a sample.
 * Its parameters, P[i] 0..127 (NZV_*; the rest of the sixteen spare): */
enum { NZV_TYPE, NZV_PITCH, NZV_FILT, NZV_FREQ, NZV_RESO, NZV_SWEEP, NZV_STIME, NZV_DECAY, NZV_ATTACK, NZV_DRIVE,
       NNZV };
enum { NZT_WHITE, NZT_LFSR, NZT_METAL, NZT_CRACKLE };
#define NZV_VOICES 16

static const float NZV_METAL[6] = {1.0f, 1.4471f, 1.6170f, 1.9265f, 2.5028f, 2.6637f};

typedef struct {
    float mph[6], f, clk, held;          /* the metal's phases; the pitch (cycles a sample); the LFSR's clock, its step */
    float hz, sweep, senv, ks;           /* the cutoff, its sweep (octaves) and that's fall */
    float amp, ka, att, katt, k, drive, vel;
    svf_t s1, s2;
    uint32_t rng, lfsr, age, stamp;
    uint8_t on, bus, type, filt;
} nzv_voice_t;

static nzv_voice_t nzv_v[NZV_VOICES];
static uint32_t nzv_age;

static void nzv_hit(int32_t note, float vel, const uint8_t *P)
{
    uint32_t i, pick = 0, oldest = 0xFFFFFFFFu;
    nzv_voice_t *v;
    float att;
    for (i = 0; i < NZV_VOICES; i++) {
        if (!nzv_v[i].on) {
            pick = i;
            break;
        }
        if (nzv_v[i].age < oldest) {
            oldest = nzv_v[i].age;
            pick = i;
        }
    }
    v = &nzv_v[pick];
    v->on = 0;
    for (i = 0; i < 6u; i++)
        v->mph[i] = 0.0f;
    v->s1.ic1 = v->s1.ic2 = v->s2.ic1 = v->s2.ic2 = 0.0f;
    v->type = (uint8_t)(P[NZV_TYPE] >> 5);   /* 4 types */
    v->filt = (uint8_t)(P[NZV_FILT] * 3u / 128u);   /* band, high, low */
    v->f = 440.0f * fm_exp2f(((float)note + ((float)P[NZV_PITCH] - 64.0f) * 0.375f - 69.0f) / 12.0f) / 44100.0f;
    v->clk = v->held = 0.0f;
    v->hz = 200.0f * fm_exp2f((float)P[NZV_FREQ] / 127.0f * 6.13f);   /* 200 Hz .. 14 kHz */
    v->k = 1.0f / (0.5f * fm_exp2f((float)P[NZV_RESO] / 127.0f * 4.0f));   /* Q 0.5 .. 8 */
    v->sweep = ((float)P[NZV_SWEEP] - 64.0f) / 64.0f * 4.0f;   /* +-4 octaves, falling to the cutoff */
    v->senv = 1.0f;
    v->ks = fm_expf(-32.0f / (fmd_secs(P[NZV_STIME], 0.003f, 0.3f) * 44100.0f));   /* (a block's fall) */
    v->ka = fm_expf(-6.9f / (fmd_secs(P[NZV_DECAY], 0.004f, 2.0f) * 44100.0f));
    att = (float)P[NZV_ATTACK] / 127.0f * 0.05f;
    v->att = att > 0.0001f ? 0.0f : 1.0f;
    v->katt = att > 0.0001f ? 1.0f / (att * 44100.0f) : 1.0f;
    v->drive = (float)P[NZV_DRIVE] / 127.0f;
    v->amp = 1.0f;
    v->vel = vel * 0.5f;
    v->rng = 0x9E3779B9u * (++nzv_age);
    v->lfsr = 0x5Bu;
    v->age = nzv_age;
    v->bus = dsp_bus < DSP_NBUS ? dsp_bus : 0u;
    v->stamp = dsp_stamp;
    v->on = 1;
    inst_hits++;
}

static void nzv_render(float *l0, float *r0, uint32_t n)
{
    float level = 0.0f;
    uint32_t i, j;
    (void)l0;
    (void)r0;
    for (j = 0; j < NZV_VOICES; j++) {
        nzv_voice_t *v = &nzv_v[j];
        float *l, *r, dg;
        svf_c_t c, c2 = {0.0f, 0.0f, 0.0f, 1.0f};
        if (!v->on)
            continue;
        dsp_cost_to(v->bus);   /* (0.32: the CPU monitor) */
        l = bus_l[v->bus];
        r = bus_r[v->bus];
        c = svf_coef(svf_g(v->hz * fm_exp2f(v->sweep * v->senv)), v->k);   /* (this block's cutoff) */
        if (v->filt == 1u)
            c2 = svf_coef(svf_g(v->hz * fm_exp2f(v->sweep * v->senv) * 0.7f), 1.2f);
        v->senv *= v->ks;
        dg = 1.0f + v->drive * 5.0f;
        for (i = 0; i < n; i++) {
            float src, x;
            svf_out_t o;
            v->rng = v->rng * 1664525u + 1013904223u;
            switch (v->type) {
            case NZT_WHITE:
                src = (float)(int32_t)v->rng * (1.0f / 2147483648.0f);
                break;
            case NZT_LFSR:
                v->clk += v->f * 8.0f;
                while (v->clk >= 1.0f) {
                    uint32_t b = (v->lfsr ^ (v->lfsr >> 1)) & 1u;
                    v->clk -= 1.0f;
                    v->lfsr = (v->lfsr >> 1) | (b << 6);
                    v->held = (v->lfsr & 1u) ? 1.0f : -1.0f;
                }
                src = v->held;
                break;
            case NZT_METAL: {
                uint32_t k;
                src = 0.0f;
                for (k = 0; k < 6u; k++) {
                    v->mph[k] += v->f * NZV_METAL[k];
                    v->mph[k] -= fm_floorf(v->mph[k]);
                    src += v->mph[k] < 0.5f ? 0.3f : -0.3f;
                }
                break;
            }
            default:                     /* crackle: an impulse at random, about 4 x the pitch a second */
                if ((v->rng >> 8) * (1.0f / 16777216.0f) < v->f * 4.0f)
                    v->held = (v->rng & 1u) ? 1.0f : -1.0f;
                else
                    v->held *= 0.6f;
                src = v->held;
                break;
            }
            o = svf_tick(&v->s1, src, &c);
            if (v->filt == 1u)           /* high: a second pole, crisper */
                x = svf_tick(&v->s2, o.hp, &c2).hp;
            else
                x = v->filt == 2u ? o.lp : o.bp * 1.5f;
            if (v->att < 1.0f) {
                v->att += v->katt;
                x *= v->att;
            }
            x *= v->amp;
            if (v->drive > 0.0f) {
                float y = fm_clampf(x * dg, -3.0f, 3.0f);
                x = y * (27.0f + y * y) / (27.0f + 9.0f * y * y) / (1.0f + v->drive * 1.5f);
            }
            x *= v->vel;
            l[i] += x;
            r[i] += x;
            v->amp *= v->ka;
        }
        level += v->amp * v->vel;
        if (v->amp < 0.001f)
            v->on = 0;
    }
    inst_level[I_NZV] = level;
}

static void nzv_choke(uint32_t bus, uint32_t before)
{
    uint32_t j;
    for (j = 0; j < NZV_VOICES; j++) {
        nzv_voice_t *v = &nzv_v[j];
        if (v->on && v->bus == bus && v->stamp < before)
            v->ka = fm_minf(v->ka, 0.985f);
    }
}
