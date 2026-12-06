/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* NOISE: noise bursts, claps, hats. Noise through a resonant band-pass at the note, in one to four bursts, then a tail.
 *   BURSTS  how many bursts, 1 .. 4 (a clap is three or four)
 *   SPACE   the gap between them, 4 .. 30 ms
 *   RESO    the band-pass's resonance: from a hiss to a pitched ring
 *   TAIL    the tail's length, 15 ms .. 1.2 s
 * Form: static (noise_glyph). */
#define NOISE_VOICES 4

typedef struct {
    svf_t f;
    float g, k, env, kt, burst_env, vel;
    uint32_t t, bursts, space, noise, age;
    uint8_t on;
} noise_voice_t;
static noise_voice_t noise_v[NOISE_VOICES];
static uint32_t noise_age;

static void noise_hit(int32_t note, float vel, const float *p)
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
    v = &noise_v[pick];
    v->on = 0;
    v->f.ic1 = v->f.ic2 = 0.0f;
    v->g = svf_g(dsp_note_f((float)note) * 4.0f);       /* the band sits two octaves over the note */
    v->k = 2.0f - 1.9f * p[2];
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
    inst_hits++;
}

static void noise_render(float *l, float *r, uint32_t n)
{
    float kb = dsp_fall(0.003f), level = 0.0f;
    uint32_t i, j;
    for (j = 0; j < NOISE_VOICES; j++) {
        noise_voice_t *v = &noise_v[j];
        if (!v->on)
            continue;
        for (i = 0; i < n; i++) {
            float x = dsp_noise(&v->noise), a, s;
            svf_out_t o;
            uint32_t b = v->t / v->space;
            if (b < v->bursts && v->t % v->space == 0u)      /* each burst restarts its envelope */
                v->burst_env = 1.0f;
            a = b < v->bursts - 1u ? v->burst_env : v->env;  /* bursts, then the last one's tail */
            o = svf_run(&v->f, x, v->g, v->k);
            s = (o.bp * (1.2f - 0.5f * v->k) + 0.25f * o.hp) * a * v->vel * 0.6f;
            l[i] += s * (j & 1u ? 0.8f : 1.0f);
            r[i] += s * (j & 1u ? 1.0f : 0.8f);
            v->burst_env *= kb;
            if (b >= v->bursts - 1u)
                v->env *= v->kt;
            v->t++;
        }
        level += v->env * v->vel;
        if (v->env < 0.0002f)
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
