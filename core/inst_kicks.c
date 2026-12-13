/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* KICKS: sub kicks. A sine that drops from high above the note to it, a click, and drive.
 *   DROP   how far above the note the pitch starts, 0 .. 48 semitones
 *   SPEED  how fast it falls, 80 ms .. 3 ms (and the body shortens with it)
 *   CLICK  the attack: a short noise and square tick
 *   DRIVE  into a soft clip: round to square
 * Hidden: h0 a longer body, h1 a low thud of noise, h2 a second harmonic, h3 a shorter body.
 * Form: pressure (kicks_glyph). */
#define KICKS_VOICES 4

typedef struct {
    float ph, f, drop, penv, kp, env, k, click, cenv, drive, vel, thud, lp, harm;
    uint32_t noise, age;
    uint8_t on, bus;
    uint32_t stamp;
} kicks_voice_t;
static kicks_voice_t kicks_v[KICKS_VOICES];
static uint32_t kicks_age;

static void kicks_hit(int32_t note, float vel, const float *p, const float *h)
{
    uint32_t i, pick = 0, oldest = 0xFFFFFFFFu;
    kicks_voice_t *v;
    for (i = 0; i < KICKS_VOICES; i++) {
        if (!kicks_v[i].on) {
            pick = i;
            break;
        }
        if (kicks_v[i].age < oldest) {
            oldest = kicks_v[i].age;
            pick = i;
        }
    }
    if (!h)
        h = DSP_ZERO4;
    v = &kicks_v[pick];
    v->on = 0;
    v->ph = 0.0f;
    v->f = dsp_note_f((float)note) / SR;
    v->drop = fm_exp2f(p[0] * 4.0f) - 1.0f;          /* 0 .. 15: up to four octaves above */
    v->penv = 1.0f;
    v->kp = dsp_fall(0.080f * fm_exp2f(-p[1] * 4.7f));
    v->env = 1.0f;
    v->k = dsp_fall((0.42f - 0.30f * p[1]) * fm_exp2f(2.0f * h[0] - 3.0f * h[3]));
    v->thud = h[1];
    v->harm = h[2] * 0.5f;
    v->lp = 0.0f;
    v->click = p[2];
    v->cenv = 1.0f;
    v->drive = 1.0f + p[3] * 7.0f;
    v->vel = vel;
    v->noise = 0x2545F491u * (++kicks_age);
    v->age = kicks_age;
    v->on = 1;
    v->bus = dsp_bus < DSP_NBUS ? dsp_bus : 0u;
    v->stamp = dsp_stamp;
    inst_hits++;
}

static void kicks_render(float *l0, float *r0, uint32_t n)   /* each voice into its bus (bus_l, bus_r) */
{
    (void)l0;
    (void)r0;
    float kc = dsp_fall(0.0025f), level = 0.0f;
    uint32_t i, j;
    for (j = 0; j < KICKS_VOICES; j++) {
        kicks_voice_t *v = &kicks_v[j];
        if (!v->on)
            continue;
        dsp_cost_to(v->bus);   /* (0.32: the CPU monitor) */
        float *l = bus_l[v->bus], *r = bus_r[v->bus];
        for (i = 0; i < n; i++) {
            float s = dsp_sin(v->ph) + v->harm * dsp_sin(2.0f * v->ph), c, nz = dsp_noise(&v->noise);
            v->lp += (nz - v->lp) * 0.02f;               /* the thud: noise, low-passed near 140 Hz */
            s += v->lp * v->thud * 4.0f;
            c = (nz * 0.6f + (v->ph < 0.5f ? 0.5f : -0.5f)) * v->click * v->cenv;
            s = fm_tanhf((s + c) * v->drive) * (1.0f / fm_tanhf(v->drive)) * v->env * v->vel * 0.55f;
            l[i] += s;
            r[i] += s;
            v->ph += v->f * (1.0f + v->drop * v->penv);
            v->ph -= fm_floorf(v->ph);
            v->penv *= v->kp;
            v->env *= v->k;
            v->cenv *= kc;
        }
        level += v->env * v->vel;
        if (v->env < 0.001f)            /* -60 dB: done */
            v->on = 0;
    }
    inst_level[I_KICKS] = level;
}

/* Form: pressure. A heavy body (its size: DRIVE) with rings sagging below it, the way the pitch falls: DROP spaces
 * and sinks them, SPEED sets how many (a slow fall rings longer), CLICK a spike on top. A hit pushes the rings out. */
static void kicks_glyph(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo)
{
    int32_t rings = 1 + (int32_t)((1.0f - p[1]) * 3.99f), i;
    float body = r * (0.24f + 0.20f * p[3]), gap = r * (0.08f + 0.12f * p[0]) * (1.0f + 0.5f * pulse);
    for (i = rings; i >= 1; i--) {
        int32_t rr = (int32_t)(body + gap * (float)i), sag = (int32_t)(p[0] * r * 0.06f * (float)i);
        if (rr < (int32_t)r)
            ui_circle(cx, cy + sag, rr, i == 1 ? ink : echo);
    }
    ui_disc(cx, cy, (int32_t)body, ink);
    if (p[2] > 0.05f)                                         /* the click */
        cv_rect(cx - 1, cy - (int32_t)body - (int32_t)(r * 0.34f * p[2]) - 2, 3, (int32_t)(r * 0.34f * p[2]) + 1, ink);
}

/* a track's older voices, faded out in about 10 ms: the voices on bus started before stamp (bank_choke) */
static void kicks_choke(uint32_t bus, uint32_t before)
{
    uint32_t j;
    for (j = 0; j < KICKS_VOICES; j++) {
        kicks_voice_t *v = &kicks_v[j];
        if (!v->on || v->bus != bus || v->stamp >= before)
            continue;
        {
            v->k = fm_minf(v->k, 0.985f);
        }
    }
}
