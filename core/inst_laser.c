/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* LASER: lasers and pitch dives. A saw diving from octaves above the note, through a resonant low-pass that dives
 * with it.
 *   DIVE   how far it falls, 0 .. 6 octaves
 *   SPEED  how fast, 600 ms .. 4 ms
 *   RESO   the low-pass's resonance: a whistle on top
 *   DECAY  the hit's length, 20 ms .. 1.5 s
 * Glyph: a crop-circle line with a head: a beam angled down from a small disc (its length: DIVE), rings around the
 * head (RESO), dots trailing behind (DECAY), the angle steeper with SPEED. */
#define LASER_VOICES 4

typedef struct {
    svf_t f;
    float ph, fbase, dive, denv, kd, env, k, res, vel;
    uint32_t age;
    uint8_t on;
} laser_voice_t;
static laser_voice_t laser_v[LASER_VOICES];
static uint32_t laser_age;

static void laser_hit(int32_t note, float vel, const float *p)
{
    uint32_t i, pick = 0, oldest = 0xFFFFFFFFu;
    laser_voice_t *v;
    for (i = 0; i < LASER_VOICES; i++) {
        if (!laser_v[i].on) {
            pick = i;
            break;
        }
        if (laser_v[i].age < oldest) {
            oldest = laser_v[i].age;
            pick = i;
        }
    }
    v = &laser_v[pick];
    v->on = 0;
    v->f.ic1 = v->f.ic2 = 0.0f;
    v->ph = 0.0f;
    v->fbase = dsp_note_f((float)note);
    v->dive = p[0] * 6.0f;
    v->denv = 1.0f;
    v->kd = dsp_fall(0.6f * fm_exp2f(-p[1] * 7.2f));
    v->env = 1.0f;
    v->k = dsp_fall(0.02f * fm_exp2f(p[3] * 6.2f));
    v->res = 2.0f - 1.85f * p[2];
    v->vel = vel;
    v->age = ++laser_age;
    v->on = 1;
    inst_hits++;
}

static void laser_render(float *l, float *r, uint32_t n)
{
    float level = 0.0f;
    uint32_t i, j;
    for (j = 0; j < LASER_VOICES; j++) {
        laser_voice_t *v = &laser_v[j];
        float g = 0.0f, inc = 0.0f;
        if (!v->on)
            continue;
        for (i = 0; i < n; i++) {
            float s;
            if ((i & 15u) == 0u) {               /* the pitch and the filter, every 16 samples */
                float hz = v->fbase * fm_exp2f(v->dive * v->denv);
                g = svf_g(fm_minf(hz * 3.0f, 16000.0f));
                inc = fm_minf(hz, 18000.0f) / SR;
            }
            v->ph += inc;
            v->ph -= fm_floorf(v->ph);
            s = svf_run(&v->f, 2.0f * v->ph - 1.0f, g, v->res).lp * v->env * v->vel * 0.42f;
            l[i] += s * (j & 1u ? 0.7f : 1.0f);
            r[i] += s * (j & 1u ? 1.0f : 0.7f);
            v->denv *= v->kd;
            v->env *= v->k;
        }
        level += v->env * v->vel;
        if (v->env < 0.0002f)
            v->on = 0;
    }
    inst_level[I_LASER] = level;
}

static void laser_glyph(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo)
{
    float len = r * (0.4f + 0.55f * p[0]), ang = 0.32f + 0.12f * p[1];   /* turns: down and to the right */
    int32_t hx, hy, ex, ey, i, rings = (int32_t)(p[2] * 3.99f), trail = 1 + (int32_t)(p[3] * 4.99f), x, y;
    ui_polar(cx, cy, len * 0.5f, ang + 0.5f, &hx, &hy);       /* the head, up and to the left */
    ui_polar(cx, cy, len * 0.5f, ang, &ex, &ey);              /* the beam's end */
    cv_line(hx, hy, ex, ey, ink);
    cv_line(hx + 1, hy, ex + 1, ey, ink);
    ui_disc(hx, hy, (int32_t)(r * 0.13f * (1.0f + 0.4f * pulse)), ink);
    for (i = 0; i < rings; i++)
        ui_circle(hx, hy, (int32_t)(r * (0.20f + 0.08f * (float)i)), i ? echo : ink);
    for (i = 1; i <= trail; i++) {                            /* dots past the end, fading out */
        ui_polar(ex, ey, r * 0.11f * (float)i, ang, &x, &y);
        ui_disc(x, y, (int32_t)(r * 0.05f) + (i == 1 ? 1 : 0), i <= 2 ? ink : echo);
    }
    ui_circle(ex, ey, (int32_t)(r * 0.07f) + 1, ink);
}
