/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* PING: digital pings and bloops. A pure tone that glides onto the note, shaped from a sine toward a square, then
 * crushed (fewer samples, fewer levels: the grit of old sound chips).
 *   GLIDE  how far it glides, 0 .. 4 octaves (falling from above; rising from below with h0)
 *   SHAPE  sine .. square
 *   CRUSH  the sample rate and the bits taken away
 *   DECAY  the hit's length, 10 ms .. 2.5 s
 * Hidden: h0 above half: glides up from below, h1 a slower glide, h2 an octave partial, h3 a wobble (bubbles). */
#define PING_VOICES 6

typedef struct {
    float ph, ph2, wob, f, glide, genv, kg, env, k, drive, norm, vel, oct, wdepth, hold, q;
    uint32_t hn, hc, age;
    uint8_t on, bus;
    uint32_t stamp;
} ping_voice_t;
static ping_voice_t ping_v[PING_VOICES];
static uint32_t ping_age;

static void ping_hit(int32_t note, float vel, const float *p, const float *h)
{
    uint32_t i, pick = 0, oldest = 0xFFFFFFFFu;
    ping_voice_t *v;
    if (!h)
        h = DSP_ZERO4;
    for (i = 0; i < PING_VOICES; i++) {
        if (!ping_v[i].on) {
            pick = i;
            break;
        }
        if (ping_v[i].age < oldest) {
            oldest = ping_v[i].age;
            pick = i;
        }
    }
    v = &ping_v[pick];
    v->on = 0;
    v->ph = v->ph2 = v->wob = v->hold = 0.0f;
    v->f = dsp_note_f((float)note) / SR;
    v->glide = p[0] * 4.0f * (h[0] > 0.5f ? -1.0f : 1.0f);
    v->genv = 1.0f;
    v->kg = dsp_fall(0.018f * fm_exp2f(4.0f * h[1]));
    v->drive = 1.0f + p[1] * 14.0f;
    v->norm = 1.0f / fm_tanhf(v->drive);
    v->hn = 1u + (uint32_t)(p[2] * p[2] * 24.0f);              /* hold each sample this many */
    v->hc = 0;
    v->q = p[2] > 0.02f ? fm_exp2f(10.0f - 7.0f * p[2]) : 0.0f;   /* levels: 1024 .. 8 */
    v->oct = h[2] * 0.6f;
    v->wdepth = h[3] * 0.08f;
    v->env = 1.0f;
    v->k = dsp_fall(0.01f * fm_exp2f(p[3] * 8.0f));
    v->vel = vel;
    v->age = ++ping_age;
    v->on = 1;
    v->bus = dsp_bus < DSP_NBUS ? dsp_bus : 0u;
    v->stamp = dsp_stamp;
    inst_hits++;
}

static void ping_render(float *l0, float *r0, uint32_t n)   /* each voice into its bus (bus_l, bus_r) */
{
    (void)l0;
    (void)r0;
    float level = 0.0f;
    uint32_t i, j;
    for (j = 0; j < PING_VOICES; j++) {
        ping_voice_t *v = &ping_v[j];
        float inc = 0.0f;
        if (!v->on)
            continue;
        dsp_cost_to(v->bus);   /* (0.32: the CPU monitor) */
        float *l = bus_l[v->bus], *r = bus_r[v->bus];
        for (i = 0; i < n; i++) {
            float s;
            if ((i & 7u) == 0u)                          /* the pitch, every 8 samples */
                inc = fm_minf(v->f * fm_exp2f(v->glide * v->genv + v->wdepth * dsp_sin(v->wob)), 0.45f);
            if (v->hc == 0u) {
                s = fm_tanhf(dsp_sin(v->ph) * v->drive) * v->norm + v->oct * dsp_sin(v->ph2);
                if (v->q > 0.0f)
                    s = fm_floorf(s * v->q + 0.5f) / v->q;
                v->hold = s;
            }
            if (++v->hc >= v->hn)
                v->hc = 0;
            s = v->hold * v->env * v->vel * 0.34f;
            l[i] += s * (j & 1u ? 0.8f : 1.0f);
            r[i] += s * (j & 1u ? 1.0f : 0.8f);
            v->ph += inc;
            v->ph2 += inc * 2.0f;
            v->wob += 11.0f / SR;
            v->ph -= fm_floorf(v->ph);
            v->ph2 -= fm_floorf(v->ph2);
            v->wob -= fm_floorf(v->wob);
            v->genv *= v->kg;
            v->env *= v->k;
        }
        level += v->env * v->vel;
        if (v->env < 0.001f)            /* -60 dB: done */
            v->on = 0;
    }
    inst_level[I_PING] = level;
}

/* a track's older voices, faded out in about 10 ms: the voices on bus started before stamp (bank_choke) */
static void ping_choke(uint32_t bus, uint32_t before)
{
    uint32_t j;
    for (j = 0; j < PING_VOICES; j++) {
        ping_voice_t *v = &ping_v[j];
        if (!v->on || v->bus != bus || v->stamp >= before)
            continue;
        {
            v->k = fm_minf(v->k, 0.985f);
        }
    }
}
