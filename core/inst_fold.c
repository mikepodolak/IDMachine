/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* FOLD: wavefold zaps. A sine whose pitch falls from above the note, driven into a sine wavefolder: the louder the
 * drive, the more times the wave folds back on itself (a bright, buzzing, vocal edge), and the fold dies away faster
 * than the hit.
 *   FOLD   how hard the wave is driven into the folder at the strike
 *   DROP   how far above the note the pitch starts, 0 .. 5 octaves
 *   SPEED  how fast the pitch and the fold fall, 250 ms .. 3 ms
 *   DECAY  the hit's length, 10 ms .. 2.5 s
 * Hidden: h0 above half: the pitch rises to the note instead, h1 a sub an octave down, h2 the fold lingers, h3 noise
 * shaking the phase (a buzz). */
#define FOLD_VOICES 4

typedef struct {
    float ph, ph2, f, drop, penv, kp, env, k, fold, fenv, kf, vel, sub, nz;
    uint32_t noise, age;
    uint8_t on, rise, bus;
    uint32_t stamp;
} fold_voice_t;
static fold_voice_t fold_v[FOLD_VOICES];
static uint32_t fold_age;

static void fold_hit(int32_t note, float vel, const float *p, const float *h)
{
    uint32_t i, pick = 0, oldest = 0xFFFFFFFFu;
    fold_voice_t *v;
    if (!h)
        h = DSP_ZERO4;
    for (i = 0; i < FOLD_VOICES; i++) {
        if (!fold_v[i].on) {
            pick = i;
            break;
        }
        if (fold_v[i].age < oldest) {
            oldest = fold_v[i].age;
            pick = i;
        }
    }
    v = &fold_v[pick];
    v->on = 0;
    v->ph = v->ph2 = 0.0f;
    v->f = dsp_note_f((float)note) / SR;
    v->drop = fm_exp2f(p[1] * 5.0f) - 1.0f;
    v->rise = h[0] > 0.5f;
    v->penv = 1.0f;
    v->kp = dsp_fall(0.25f * fm_exp2f(-p[2] * 6.4f));
    v->fold = 0.3f + p[0] * 7.0f;
    v->fenv = 1.0f;
    v->kf = dsp_fall(0.25f * fm_exp2f(-p[2] * 5.0f) * fm_exp2f(3.0f * h[2]));
    v->env = 1.0f;
    v->k = dsp_fall(0.01f * fm_exp2f(p[3] * 8.0f));
    v->sub = h[1] * 0.7f;
    v->nz = h[3] * 0.06f;
    v->vel = vel;
    v->noise = 0x5851F42Du * (++fold_age);
    v->age = fold_age;
    v->on = 1;
    v->bus = dsp_bus < DSP_NBUS ? dsp_bus : 0u;
    v->stamp = dsp_stamp;
    inst_hits++;
}

static void fold_render(float *l0, float *r0, uint32_t n)   /* each voice into its bus (bus_l, bus_r) */
{
    (void)l0;
    (void)r0;
    float level = 0.0f;
    uint32_t i, j;
    for (j = 0; j < FOLD_VOICES; j++) {
        fold_voice_t *v = &fold_v[j];
        if (!v->on)
            continue;
        dsp_cost_to(v->bus);   /* (0.32: the CPU monitor) */
        float *l = bus_l[v->bus], *r = bus_r[v->bus];
        for (i = 0; i < n; i++) {
            float x = dsp_sin(v->ph) * (1.0f + v->fold * v->fenv), s;
            s = dsp_sin(x * 0.25f);                 /* the folder: a sine of the driven sine */
            s = (s + v->sub * dsp_sin(v->ph2)) * v->env * v->vel * 0.30f;
            l[i] += s * (j & 1u ? 0.75f : 1.0f);
            r[i] += s * (j & 1u ? 1.0f : 0.75f);
            {
                float inc = v->f * (1.0f + v->drop * (v->rise ? 1.0f - v->penv : v->penv));
                if (v->rise)                             /* rising: from a fraction of the note up to it */
                    inc = v->f * (1.0f + v->drop * (1.0f - v->penv)) / (1.0f + v->drop);
                inc = fm_minf(inc, 0.45f);
                v->ph += inc + v->nz * dsp_noise(&v->noise);
                v->ph2 += inc * 0.5f;
            }
            v->ph -= fm_floorf(v->ph);
            v->ph2 -= fm_floorf(v->ph2);
            v->penv *= v->kp;
            v->fenv *= v->kf;
            v->env *= v->k;
        }
        level += v->env * v->vel;
        if (v->env < 0.001f)            /* -60 dB: done */
            v->on = 0;
    }
    inst_level[I_FOLD] = level;
}

/* a track's older voices, faded out in about 10 ms: the voices on bus started before stamp (bank_choke) */
static void fold_choke(uint32_t bus, uint32_t before)
{
    uint32_t j;
    for (j = 0; j < FOLD_VOICES; j++) {
        fold_voice_t *v = &fold_v[j];
        if (!v->on || v->bus != bus || v->stamp >= before)
            continue;
        {
            v->k = fm_minf(v->k, 0.985f);
        }
    }
}
