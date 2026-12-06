/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* KICKS: sub kicks. A sine that drops from high above the note to it, a click, and drive.
 *   DROP   how far above the note the pitch starts, 0 .. 48 semitones
 *   SPEED  how fast it falls, 80 ms .. 3 ms (and the body shortens with it)
 *   CLICK  the attack: a short noise and square tick
 *   DRIVE  into a soft clip: round to square
 * Glyph: a crop-circle "key". A disc at the foot (its size: DRIVE), a spine up from it (its length: DROP), nodes on the
 * spine (their count: SPEED), tick marks at the top (CLICK). */
#define KICKS_VOICES 4

typedef struct {
    float ph, f, drop, penv, kp, env, k, click, cenv, drive, vel;
    uint32_t noise, age;
    uint8_t on;
} kicks_voice_t;
static kicks_voice_t kicks_v[KICKS_VOICES];
static uint32_t kicks_age;

static void kicks_hit(int32_t note, float vel, const float *p)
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
    v = &kicks_v[pick];
    v->on = 0;
    v->ph = 0.0f;
    v->f = dsp_note_f((float)note) / SR;
    v->drop = fm_exp2f(p[0] * 4.0f) - 1.0f;          /* 0 .. 15: up to four octaves above */
    v->penv = 1.0f;
    v->kp = dsp_fall(0.080f * fm_exp2f(-p[1] * 4.7f));
    v->env = 1.0f;
    v->k = dsp_fall(0.42f - 0.30f * p[1]);
    v->click = p[2];
    v->cenv = 1.0f;
    v->drive = 1.0f + p[3] * 7.0f;
    v->vel = vel;
    v->noise = 0x2545F491u * (++kicks_age);
    v->age = kicks_age;
    v->on = 1;
    inst_hits++;
}

static void kicks_render(float *l, float *r, uint32_t n)
{
    float kc = dsp_fall(0.0025f), level = 0.0f;
    uint32_t i, j;
    for (j = 0; j < KICKS_VOICES; j++) {
        kicks_voice_t *v = &kicks_v[j];
        if (!v->on)
            continue;
        for (i = 0; i < n; i++) {
            float s = fm_sin_turns(v->ph), c;
            c = (dsp_noise(&v->noise) * 0.6f + (v->ph < 0.5f ? 0.5f : -0.5f)) * v->click * v->cenv;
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
        if (v->env < 0.0002f)
            v->on = 0;
    }
    inst_level[I_KICKS] = level;
}

static void kicks_glyph(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo)
{
    int32_t foot = cy + (int32_t)(r * 0.55f), top = cy - (int32_t)(r * (0.15f + 0.75f * p[0]));
    int32_t nodes = 1 + (int32_t)(p[1] * 3.99f), i, ticks = (int32_t)(p[2] * 3.99f);
    float big = r * (0.22f + 0.22f * p[3]) * (1.0f + 0.25f * pulse);
    cv_rect(cx - 1, top, 3, foot - top, ink);                  /* the spine */
    ui_disc(cx, foot, (int32_t)big, ink);                     /* the foot */
    ui_circle(cx, foot, (int32_t)(big + r * 0.12f), echo);
    for (i = 0; i < nodes; i++) {                             /* nodes up the spine */
        int32_t y = top + (foot - top) * (i + 1) / (nodes + 2);
        ui_disc(cx, y, (int32_t)(r * 0.07f) + 1, ink);
    }
    ui_circle(cx, top, (int32_t)(r * 0.10f) + 1, ink);        /* the head: a ring */
    for (i = 0; i < ticks; i++)                               /* the click: ticks beside the head */
        cv_rect(cx + (int32_t)(r * 0.22f), top - 4 + 4 * i, (int32_t)(r * 0.18f), 2, ink);
}
