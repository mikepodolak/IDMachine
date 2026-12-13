/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* NOISE: noise bursts, claps, hats. Noise through a resonant band-pass at the note, in one to four bursts, then a tail.
 *   BURSTS  how many bursts, 1 .. 4 (a clap is three or four)
 *   SPACE   the gap between them, 4 .. 30 ms
 *   RESO    the band-pass's resonance: from a hiss to a pitched ring
 *   TAIL    the tail's length, 15 ms .. 1.2 s
 * Hidden: h0 the band higher (up to two octaves more), h1 high-passed air over the band, h2 a wider stereo spread, h3 longer
 * bursts.
 * Form: static (noise_glyph). */
#define NOISE_VOICES 4

typedef struct {
    svf_t f;
    svf_c_t c;
    float g, k, env, kt, burst_env, vel, kb, hpm, pl, pr;
    uint32_t t, bursts, space, noise, age;
    uint8_t on, bus;
    uint32_t stamp;
} noise_voice_t;
static noise_voice_t noise_v[NOISE_VOICES];
static uint32_t noise_age;

static void noise_hit(int32_t note, float vel, const float *p, const float *h)
{
    uint32_t i, pick = 0, oldest = 0xFFFFFFFFu;
    noise_voice_t *v;
    for (i = 0; i < NOISE_VOICES; i++) {
        if (!noise_v[i].on) {
            pick = i;
            break;
        }
        if (noise_v[i].age < oldest) {
            oldest = noise_v[i].age;
            pick = i;
        }
    }
    if (!h)
        h = DSP_ZERO4;
    v = &noise_v[pick];
    v->on = 0;
    v->f.ic1 = v->f.ic2 = 0.0f;
    v->g = svf_g(dsp_note_f((float)note) * 4.0f * fm_exp2f(2.0f * h[0]));   /* two octaves over the note, or more */
    v->hpm = 0.1f + 0.9f * h[1];
    v->kb = dsp_fall(0.003f * fm_exp2f(2.0f * h[3]));
    {
        float sp = 0.2f + 0.8f * h[2], side = (pick & 1u) ? 1.0f : -1.0f;
        v->pl = 1.0f - (side > 0.0f ? sp : 0.0f) * 0.9f;
        v->pr = 1.0f - (side < 0.0f ? sp : 0.0f) * 0.9f;
    }
    v->k = 2.0f - 1.9f * p[2];
    v->c = svf_coef(v->g, v->k);         /* (worked out once: the voice's band doesn't move) */
    v->bursts = 1u + (uint32_t)(p[0] * 3.99f);
    v->space = (uint32_t)((0.004f + 0.026f * p[1]) * SR);
    v->t = 0;
    v->env = 1.0f;
    v->kt = dsp_fall(0.015f * fm_exp2f(p[3] * 6.3f));
    v->burst_env = 1.0f;
    v->vel = vel;
    v->noise = 0x6C078965u * (++noise_age);
    v->age = noise_age;
    v->on = 1;
    v->bus = dsp_bus < DSP_NBUS ? dsp_bus : 0u;
    v->stamp = dsp_stamp;
    inst_hits++;
}

static void noise_render(float *l0, float *r0, uint32_t n)   /* each voice into its bus (bus_l, bus_r) */
{
    (void)l0;
    (void)r0;
    float level = 0.0f;
    uint32_t i, j;
    for (j = 0; j < NOISE_VOICES; j++) {
        noise_voice_t *v = &noise_v[j];
        if (!v->on)
            continue;
        dsp_cost_to(v->bus);   /* (0.32: the CPU monitor) */
        float *l = bus_l[v->bus], *r = bus_r[v->bus];
        for (i = 0; i < n; i++) {
            float x = dsp_noise(&v->noise), a, s;
            svf_out_t o;
            uint32_t b = v->t / v->space;
            if (b < v->bursts && v->t % v->space == 0u)      /* each burst restarts its envelope */
                v->burst_env = 1.0f;
            a = b < v->bursts - 1u ? v->burst_env : v->env;  /* bursts, then the last one's tail */
            o = svf_tick(&v->f, x, &v->c);
            s = (o.bp * (1.2f - 0.5f * v->k) + v->hpm * o.hp) * a * v->vel * 0.6f;
            l[i] += s * v->pl;
            r[i] += s * v->pr;
            v->burst_env *= v->kb;
            if (b >= v->bursts - 1u)
                v->env *= v->kt;
            v->t++;
        }
        level += v->env * v->vel;
        if (v->env < 0.001f)            /* -60 dB: done */
            v->on = 0;
    }
    inst_level[I_NOISE] = level;
}

/* Form: static. A field of grains: BURSTS splits it into clusters, SPACE spreads them apart, RESO pulls the grains
 * into lines (a pitched ring), TAIL makes the field taller. It crackles while it sounds. */
static void noise_glyph(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo)
{
    int32_t bursts = 1 + (int32_t)(p[0] * 3.99f), b, i, n = 26 + (int32_t)(p[3] * 30.0f);
    float w = r * 1.5f / (float)bursts, gapf = 0.15f + 0.45f * p[1], h = r * (0.5f + 0.9f * p[3]);
    uint32_t seed = pulse > 0.05f ? plat_ms() / 50u : 7u;
    int32_t rows = 2 + (int32_t)((1.0f - p[2]) * 10.0f);   /* RESO: fewer, stronger lines */
    for (b = 0; b < bursts; b++) {
        float x0 = (float)cx - r * 0.75f + w * (float)b + w * gapf * 0.5f, cw = w * (1.0f - gapf);
        for (i = 0; i < n / bursts + 6; i++) {
            uint32_t hsh = ((uint32_t)(i + 1) * 2654435761u) ^ ((uint32_t)(b + 1) * 40503u) ^ (seed * 97u);
            int32_t x = (int32_t)(x0 + cw * (float)(hsh & 255u) / 255.0f);
            int32_t row = (int32_t)((hsh >> 8) % (uint32_t)rows);
            int32_t y = cy - (int32_t)(h * 0.5f) + (int32_t)(h * (float)row / (float)(rows > 1 ? rows - 1 : 1));
            if (p[2] < 0.4f)                                  /* little RESO: grains scatter off the lines */
                y += (int32_t)((hsh >> 16) % 5u) - 2;
            cv_rect(x, y, 2, 2, (hsh >> 24) & 3u ? ink : echo);
        }
    }
}

/* a track's older voices, faded out in about 10 ms: the voices on bus started before stamp (bank_choke) */
static void noise_choke(uint32_t bus, uint32_t before)
{
    uint32_t j;
    for (j = 0; j < NOISE_VOICES; j++) {
        noise_voice_t *v = &noise_v[j];
        if (!v->on || v->bus != bus || v->stamp >= before)
            continue;
        {
            v->kt = fm_minf(v->kt, 0.985f);
            v->bursts = 1u;              /* (no more bursts) */
        }
    }
}
