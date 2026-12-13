/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* METAL: FM metal hits. Each hit takes its own copy of the four knobs (so a step can lock its own: parameter locks),
 * then plays two phase-modulation pairs, the second carrier bent away from the first and panned apart from it, a
 * modulator that feeds back on itself as the index rises (clang, then noise), a short noise strike, and a pitch drop.
 * Eight voices, the oldest taken. Floats (the FM-1 has an FPU); metal_render runs in the audio interrupt.
 *   RATIO  modulator : carrier, from an inharmonic table (bells, plates, glass)
 *   INDEX  modulation depth at the strike, the feedback above half, the strike's level
 *   BEND   the second carrier's ratio to the first (1.0 .. 1.9), the stereo spread and the pitch drop's depth
 *   DECAY  the hit's length, 15 ms .. 2.4 s
 * Hidden (a preset's own, 0 the plain engine): h0 a deeper pitch drop, h1 a louder strike, h2 the second carrier
 * louder, h3 more feedback. */
#define METAL_VOICES 8

static const float METAL_RATIO[16] = {0.5f, 1.0f, 1.41f, 1.73f, 2.0f, 2.45f, 2.76f, 3.14f,
                                      3.5f, 3.9f, 4.61f, 5.41f, 6.22f, 7.32f, 8.63f, 10.7f};

typedef struct {
    float pc, pm, pc2, pm2, fb;          /* phases (turns), the modulator's last output (feedback) */
    float f;                             /* the note's frequency / sample rate */
    float env, ienv, penv, senv;         /* the hit, the index, the pitch drop, the strike */
    float k, ki, kp;                     /* their falls a sample */
    float ratio, index, bend, drop, fbk, strike, spread, c2;   /* the knobs, as the hit took them */
    float vel, hp;                       /* velocity; the strike's high-pass state */
    uint32_t noise, age;
    uint8_t on, bus;
    uint32_t stamp;
} metal_voice_t;

static metal_voice_t metal_v[METAL_VOICES];
static uint32_t metal_age;

/* a hit: note, velocity 0..1, the knobs p[4] 0..1 (the track's own, with any locks), the hidden h[4] 0..1 (0: none).
 * Any context but the render. */
static void metal_hit(int32_t note, float vel, const float *p, const float *h)
{
    uint32_t i, pick = 0, oldest = 0xFFFFFFFFu;
    float secs;
    metal_voice_t *v;
    for (i = 0; i < METAL_VOICES; i++) {
        if (!metal_v[i].on) {
            pick = i;
            break;
        }
        if (metal_v[i].age < oldest) {
            oldest = metal_v[i].age;
            pick = i;
        }
    }
    if (!h)
        h = DSP_ZERO4;
    v = &metal_v[pick];
    v->on = 0;                           /* (the render skips it while it is set up) */
    v->pc = v->pm = v->pc2 = v->pm2 = v->fb = v->hp = 0.0f;
    v->f = 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / 44100.0f;
    v->ratio = METAL_RATIO[(int32_t)(fm_clampf(p[0], 0.0f, 1.0f) * 15.99f)];
    v->index = p[1] * 1.6f;
    v->fbk = (p[1] > 0.5f ? (p[1] - 0.5f) * 1.1f : 0.0f) + 0.5f * h[3];
    v->strike = (0.15f + 0.5f * p[1]) * (1.0f + 2.0f * h[1]);
    v->bend = 1.0f + p[2] * 0.9f;
    v->drop = p[2] * 0.5f * (1.0f + 2.0f * h[0]);
    v->c2 = 0.6f + 0.6f * h[2];
    v->spread = 0.2f + 0.6f * p[2];
    secs = 0.015f * fm_exp2f(fm_clampf(p[3], 0.0f, 1.0f) * 7.3f);
    v->k = fm_expf(-1.0f / (secs * 44100.0f));
    v->ki = fm_expf(-1.0f / (secs * 0.3f * 44100.0f));
    v->kp = fm_expf(-1.0f / (0.012f * 44100.0f));
    v->env = v->ienv = v->penv = v->senv = 1.0f;
    v->vel = vel;
    v->noise = 0x9E3779B9u * (++metal_age);
    v->age = metal_age;
    v->on = 1;
    v->bus = dsp_bus < DSP_NBUS ? dsp_bus : 0u;
    v->stamp = dsp_stamp;
    inst_hits++;
}

/* one block of every sounding voice, added to l[] and r[] */
static void metal_render(float *l0, float *r0, uint32_t n)   /* each voice into its bus (bus_l, bus_r) */
{
    (void)l0;
    (void)r0;
    float ks = fm_expf(-1.0f / (0.004f * 44100.0f)), level = 0.0f;
    uint32_t i, j;
    for (j = 0; j < METAL_VOICES; j++) {
        metal_voice_t *v = &metal_v[j];
        float a1, a2;
        if (!v->on)
            continue;
        dsp_cost_to(v->bus);   /* (0.32: the CPU monitor) */
        float *l = bus_l[v->bus], *r = bus_r[v->bus];
        a1 = 0.5f + 0.5f * v->spread;    /* the carriers panned apart */
        a2 = 0.5f - 0.5f * v->spread;
        for (i = 0; i < n; i++) {
            float f = v->f * (1.0f + v->drop * v->penv), I = v->index * v->ienv, nz, s1, s2;
            float m1 = dsp_sin(v->pm + v->fbk * v->fb) * I, m2 = dsp_sin(v->pm2) * I * 0.7f;
            v->fb = m1;
            s1 = dsp_sin(v->pc + m1);
            s2 = v->c2 * dsp_sin(v->pc2 + m2);
            v->noise = v->noise * 1664525u + 1013904223u;            /* the strike: high-passed noise, 4 ms */
            nz = (float)(int32_t)v->noise * (1.0f / 2147483648.0f);
            v->hp += (nz - v->hp) * 0.25f;
            nz = (nz - v->hp) * v->strike * v->senv;
            s1 = (s1 + nz) * v->env * v->vel * 0.32f;
            s2 = (s2 + nz) * v->env * v->vel * 0.32f;
            l[i] += s1 * a1 + s2 * a2;
            r[i] += s1 * a2 + s2 * a1;
            v->pc += f;
            v->pm += f * v->ratio;
            v->pc2 += f * v->bend;
            v->pm2 += f * v->bend * v->ratio * 1.7f;
            v->pc -= fm_floorf(v->pc);
            v->pm -= fm_floorf(v->pm);
            v->pc2 -= fm_floorf(v->pc2);
            v->pm2 -= fm_floorf(v->pm2);
            v->env *= v->k;
            v->ienv *= v->ki;
            v->penv *= v->kp;
            v->senv *= ks;
        }
        level += v->env * v->vel;
        if (v->env < 0.001f)            /* -60 dB: done */
            v->on = 0;
    }
    inst_level[I_METAL] = level;
}

/* Form: hard plates. Nested polygons, rigid and bright: RATIO sets their sides (3 .. 9), INDEX how many plates
 * nest (1 .. 4), BEND twists each plate against the one outside it, DECAY draws the ringing lines off the corners. */
static void metal_glyph(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo)
{
    int32_t n = 3 + (int32_t)(p[0] * 6.99f), plates = 1 + (int32_t)(p[1] * 3.99f), i, k, x0, y0, x1, y1;
    float twist = p[2] * 0.5f / (float)n, ring = p[3];
    for (i = 0; i < plates; i++) {
        float rr = r * (0.82f + 0.12f * pulse) * (1.0f - 0.22f * (float)i), a0 = twist * (float)i;
        for (k = 0; k < n; k++) {
            ui_polar(cx, cy, rr, a0 + (float)k / (float)n, &x0, &y0);
            ui_polar(cx, cy, rr, a0 + (float)(k + 1) / (float)n, &x1, &y1);
            cv_line(x0, y0, x1, y1, ink);
            if (i == 0)                                       /* the outer plate: heavier */
                cv_line(x0 + 1, y0, x1 + 1, y1, ink);
            if (i == 0 && ring > 0.05f) {                     /* the ring: lines off the corners */
                int32_t x2, y2;
                ui_polar(cx, cy, rr + r * 0.26f * ring, (float)k / (float)n, &x2, &y2);
                cv_line(x0, y0, x2, y2, echo);
            }
        }
    }
    ui_disc(cx, cy, (int32_t)(r * 0.08f) + 1, ink);
}

/* a track's older voices, faded out in about 10 ms: the voices on bus started before stamp (bank_choke) */
static void metal_choke(uint32_t bus, uint32_t before)
{
    uint32_t j;
    for (j = 0; j < METAL_VOICES; j++) {
        metal_voice_t *v = &metal_v[j];
        if (!v->on || v->bus != bus || v->stamp >= before)
            continue;
        {
            v->k = fm_minf(v->k, 0.985f);
        }
    }
}
