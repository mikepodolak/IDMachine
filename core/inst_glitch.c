/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* GLITCH: broken machines. An FM tone whose pitch and modulator jump to random values at a rate (sample and hold),
 * crushed, and optionally stuttered: the envelope cut into repeats like a skipping buffer.
 *   RATE   how often it jumps, every 60 ms .. every 1 ms
 *   RANGE  how far the jumps go, 0 .. 3 octaves either way of the note
 *   CRUSH  the sample rate and the bits taken away
 *   DECAY  the hit's length, 10 ms .. 2.5 s
 * Hidden: h0 stutters (up to 6 repeats), h1 noise in place of the tone, h2 the FM index, h3 above zero: the same
 * glitch every hit (a fixed seed), else new each time. */
#define GLITCH_VOICES 4

static const float GLITCH_MRATIO[8] = {0.5f, 1.0f, 1.5f, 2.0f, 2.76f, 3.0f, 4.33f, 7.0f};

typedef struct {
    float pc, pm, f, fnow, mr, idx, env, k, range, vel, hold, q, noise_mix, gate;
    uint32_t every, cnt, hn, hc, rep, reps, replen, t, noise, age;
    uint8_t on, bus;
    uint32_t stamp;
} glitch_voice_t;
static glitch_voice_t glitch_v[GLITCH_VOICES];
static uint32_t glitch_age, glitch_seed = 0x3C6EF372u;

static void glitch_hit(int32_t note, float vel, const float *p, const float *h)
{
    uint32_t i, pick = 0, oldest = 0xFFFFFFFFu;
    glitch_voice_t *v;
    if (!h)
        h = DSP_ZERO4;
    for (i = 0; i < GLITCH_VOICES; i++) {
        if (!glitch_v[i].on) {
            pick = i;
            break;
        }
        if (glitch_v[i].age < oldest) {
            oldest = glitch_v[i].age;
            pick = i;
        }
    }
    v = &glitch_v[pick];
    v->on = 0;
    v->pc = v->pm = v->hold = 0.0f;
    v->f = v->fnow = dsp_note_f((float)note) / SR;
    v->mr = 1.0f;
    v->every = (uint32_t)(SR * 0.06f * fm_exp2f(-p[0] * 6.0f)) + 1u;
    v->cnt = 0;
    v->range = p[1] * 3.0f;
    v->hn = 1u + (uint32_t)(p[2] * p[2] * 20.0f);
    v->hc = 0;
    v->q = p[2] > 0.02f ? fm_exp2f(9.0f - 6.5f * p[2]) : 0.0f;
    v->idx = 0.4f + 4.0f * h[2];
    v->noise_mix = h[1];
    v->reps = (uint32_t)(h[0] * 6.0f);
    v->rep = 0;
    v->env = 1.0f;
    v->k = dsp_fall(0.01f * fm_exp2f(p[3] * 8.0f));
    v->replen = (uint32_t)(SR * (0.012f + 0.05f * p[3]));
    v->gate = 1.0f;
    v->t = 0;
    v->vel = vel;
    glitch_seed = glitch_seed * 1664525u + 1013904223u;
    v->noise = h[3] > 0.0f ? 0xA511E9B3u * (1u + (uint32_t)(h[3] * 127.0f)) : glitch_seed;
    v->age = ++glitch_age;
    v->on = 1;
    v->bus = dsp_bus < DSP_NBUS ? dsp_bus : 0u;
    v->stamp = dsp_stamp;
    inst_hits++;
}

static void glitch_render(float *l0, float *r0, uint32_t n)   /* each voice into its bus (bus_l, bus_r) */
{
    (void)l0;
    (void)r0;
    float level = 0.0f;
    uint32_t i, j;
    for (j = 0; j < GLITCH_VOICES; j++) {
        glitch_voice_t *v = &glitch_v[j];
        if (!v->on)
            continue;
        dsp_cost_to(v->bus);   /* (0.32: the CPU monitor) */
        float *l = bus_l[v->bus], *r = bus_r[v->bus];
        for (i = 0; i < n; i++) {
            float s, a;
            if (v->cnt == 0u) {                          /* a jump: a new pitch, a new modulator */
                float u = dsp_noise(&v->noise);
                uint32_t pick = v->noise >> 29;
                v->fnow = fm_minf(v->f * fm_exp2f(u * v->range), 0.4f);
                v->mr = GLITCH_MRATIO[pick];
            }
            if (++v->cnt >= v->every)
                v->cnt = 0;
            if (v->hc == 0u) {
                float m = dsp_sin(v->pm) * v->idx, nz = dsp_noise(&v->noise);
                s = dsp_sin(v->pc + m) * (1.0f - v->noise_mix) + nz * v->noise_mix;
                if (v->q > 0.0f)
                    s = fm_floorf(s * v->q + 0.5f) / v->q;
                v->hold = s;
            }
            if (++v->hc >= v->hn)
                v->hc = 0;
            if (v->rep < v->reps && v->t >= v->replen) {   /* a stutter: the envelope again, a little quieter */
                v->t = 0;
                v->rep++;
                v->env = 1.0f - 0.1f * (float)v->rep;
            }
            a = (v->rep < v->reps && v->t > v->replen * 3u / 4u) ? 0.0f : 1.0f;
            v->gate += (a - v->gate) * 0.05f;
            s = v->hold * v->env * v->gate * v->vel * 0.33f;
            l[i] += s * (j & 1u ? 0.7f : 1.0f);
            r[i] += s * (j & 1u ? 1.0f : 0.7f);
            v->pc += v->fnow;
            v->pm += v->fnow * v->mr;
            v->pc -= fm_floorf(v->pc);
            v->pm -= fm_floorf(v->pm);
            v->env *= v->k;
            v->t++;
        }
        level += v->env * v->vel;
        if (v->env < 0.001f && v->rep >= v->reps)
            v->on = 0;
    }
    inst_level[I_GLITCH] = level;
}

/* a track's older voices, faded out in about 10 ms: the voices on bus started before stamp (bank_choke) */
static void glitch_choke(uint32_t bus, uint32_t before)
{
    uint32_t j;
    for (j = 0; j < GLITCH_VOICES; j++) {
        glitch_voice_t *v = &glitch_v[j];
        if (!v->on || v->bus != bus || v->stamp >= before)
            continue;
        {
            v->k = fm_minf(v->k, 0.985f);
            v->reps = v->rep;
        }
    }
}
