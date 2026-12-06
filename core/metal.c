/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* METAL, first pass: FM metal hits. Two phase-modulation pairs, the second carrier bent away from the first, an
 * index that falls faster than the hit, a short pitch drop. Eight voices, the oldest taken. Floats (the FM-1 has
 * an FPU); called from the audio interrupt.
 *   RATIO  modulator : carrier, from an inharmonic table (bells, plates, glass)
 *   INDEX  modulation depth at the strike
 *   BEND   the second carrier's ratio to the first (1.0 .. 1.9) and the pitch drop's depth
 *   DECAY  the hit's length, 15 ms .. 2.4 s */
#define METAL_VOICES 8

static const float METAL_RATIO[16] = {0.5f, 1.0f, 1.41f, 1.73f, 2.0f, 2.45f, 2.76f, 3.14f,
                                      3.5f, 3.9f, 4.61f, 5.41f, 6.22f, 7.32f, 8.63f, 10.7f};

typedef struct {
    float pc, pm, pc2, pm2;              /* phases, turns */
    float f;                             /* the note's frequency / sample rate */
    float env, ienv, penv;               /* the hit, the index, the pitch drop */
    float vel;
    uint32_t age;
    uint8_t on;
} metal_voice_t;

static metal_voice_t metal_v[METAL_VOICES];
static uint32_t metal_age;

static void metal_hit(int32_t note, float vel)       /* any context the render does not run in */
{
    uint32_t i, pick = 0, oldest = 0xFFFFFFFFu;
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
    v = &metal_v[pick];
    v->on = 0;                           /* (the render skips it while it is set up) */
    v->pc = v->pm = v->pc2 = v->pm2 = 0.0f;
    v->f = 440.0f * fm_exp2f((float)(note - 69) / 12.0f) / 44100.0f;
    v->env = 1.0f;
    v->ienv = 1.0f;
    v->penv = 1.0f;
    v->vel = vel;
    v->age = ++metal_age;
    v->on = 1;
}

/* one block of every sounding voice, added to mono out[]; p: RATIO INDEX BEND DECAY, 0..1 */
static void metal_render(float *out, uint32_t n, const float *p)
{
    float ratio = METAL_RATIO[(int32_t)(p[0] * 15.99f)], index = p[1] * 1.6f, bend = 1.0f + p[2] * 0.9f;
    float drop = p[2] * 0.5f, secs = 0.015f * fm_exp2f(p[3] * 7.3f);   /* 15 ms .. 2.4 s */
    float k = fm_expf(-1.0f / (secs * 44100.0f)), ki = fm_expf(-1.0f / (secs * 0.3f * 44100.0f));
    float kp = fm_expf(-1.0f / (0.012f * 44100.0f));
    uint32_t i, j;
    for (j = 0; j < METAL_VOICES; j++) {
        metal_voice_t *v = &metal_v[j];
        if (!v->on)
            continue;
        for (i = 0; i < n; i++) {
            float f = v->f * (1.0f + drop * v->penv), I = index * v->ienv;
            float m1 = fm_sin_turns(v->pm) * I, m2 = fm_sin_turns(v->pm2) * I * 0.7f;
            float s = fm_sin_turns(v->pc + m1) + 0.6f * fm_sin_turns(v->pc2 + m2);
            out[i] += s * v->env * v->vel * 0.32f;
            v->pc += f;
            v->pm += f * ratio;
            v->pc2 += f * bend;
            v->pm2 += f * bend * ratio * 1.7f;
            v->pc -= fm_floorf(v->pc);
            v->pm -= fm_floorf(v->pm);
            v->pc2 -= fm_floorf(v->pc2);
            v->pm2 -= fm_floorf(v->pm2);
            v->env *= k;
            v->ienv *= ki;
            v->penv *= kp;
        }
        if (v->env < 0.0001f)            /* -80 dB: done */
            v->on = 0;
    }
}
