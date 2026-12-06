/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* DRONE, first pass: the bed under SCAPE's beat. Three FM voices on a chord (root, fifth, octave over it) that never
 * stop while it is on, each drifting on its own slow LFO, through a low-pass that breathes. Holding a key moves the
 * root; it glides there.
 *   HAZE   detune and the voices' spread: one clean tone to a wide, beating cloud
 *   DRIFT  how fast and how far the LFOs move: still to restless
 *   TONE   the FM index and the low-pass: dark to glassy
 *   DEPTH  the level and the sub an octave under
 * Glyph: concentric rings, one per voice, wavering as the LFOs move (DRIFT), spaced by HAZE, with a solid core
 * (DEPTH) and satellites on the outer ring (TONE). */
#define DRONE_N 3

static struct {
    float root, root_to;                 /* MIDI notes; glides */
    float pc[DRONE_N], pm[DRONE_N], lfo[DRONE_N], sub;
    float level, level_to;               /* on/off fade */
    svf_t f[2];
    float p[4];                          /* its knobs, set by the app each block */
} drone;

static const float DRONE_INTERVAL[DRONE_N] = {0.0f, 7.0f, 12.0f};

static void drone_set(float on, float root, const float *p)   /* any context: on 0/1, the root note, the knobs */
{
    drone.level_to = on;
    drone.root_to = root;
    drone.p[0] = p[0];
    drone.p[1] = p[1];
    drone.p[2] = p[2];
    drone.p[3] = p[3];
}

static void drone_render(float *l, float *r, uint32_t n)
{
    float haze = drone.p[0], drift = drone.p[1], tone = drone.p[2], depth = drone.p[3];
    float lfo_hz = 0.03f + 0.6f * drift * drift, lfo_amt = 0.04f + 0.5f * drift, index = 0.05f + 0.9f * tone;
    float g = svf_g(300.0f + 5000.0f * tone * tone), gain = 0.10f + 0.16f * depth;
    uint32_t i, v;
    float f[DRONE_N], m[DRONE_N], pan[DRONE_N] = {0.5f, 0.5f - 0.4f * haze, 0.5f + 0.4f * haze};
    if (drone.root == 0.0f)
        drone.root = drone.root_to;
    drone.root += (drone.root_to - drone.root) * 0.02f;           /* glide, per block */
    for (v = 0; v < DRONE_N; v++) {
        float det = (v == 1 ? -1.0f : v == 2 ? 1.0f : 0.0f) * haze * 0.25f;   /* semitones */
        drone.lfo[v] += lfo_hz * (1.0f + 0.37f * (float)v) * (float)n / SR;
        drone.lfo[v] -= fm_floorf(drone.lfo[v]);
        f[v] = dsp_note_f(drone.root + DRONE_INTERVAL[v] + det + lfo_amt * fm_sin_turns(drone.lfo[v]) * 0.3f) / SR;
        m[v] = index * (0.6f + 0.4f * fm_sin_turns(drone.lfo[v] + 0.25f));
    }
    if (drone.level_to == 0.0f && drone.level < 0.0001f) {
        inst_level[I_DRONE] = 0.0f;
        return;
    }
    for (i = 0; i < n; i++) {
        float sl = 0.0f, sr = 0.0f, s;
        drone.level += (drone.level_to - drone.level) * 0.00005f;  /* ~0.5 s in and out */
        for (v = 0; v < DRONE_N; v++) {
            s = fm_sin_turns(drone.pc[v] + m[v] * fm_sin_turns(drone.pm[v]));
            sl += s * (1.0f - pan[v]);
            sr += s * pan[v];
            drone.pc[v] += f[v];
            drone.pm[v] += f[v] * 2.0f;
            drone.pc[v] -= fm_floorf(drone.pc[v]);
            drone.pm[v] -= fm_floorf(drone.pm[v]);
        }
        s = fm_sin_turns(drone.sub) * depth * 0.6f;               /* the sub, an octave under */
        drone.sub += f[0] * 0.5f;
        drone.sub -= fm_floorf(drone.sub);
        sl = svf_run(&drone.f[0], sl + s, g, 1.2f).lp;
        sr = svf_run(&drone.f[1], sr + s, g, 1.2f).lp;
        l[i] += sl * gain * drone.level;
        r[i] += sr * gain * drone.level;
    }
    inst_level[I_DRONE] = drone.level * (0.3f + 0.7f * depth);
}

static void drone_glyph(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo)
{
    int32_t v, i, sats = (int32_t)(p[2] * 6.99f), x0 = 0, y0 = 0, x1, y1;
    float t = (float)(plat_ms() % 8000u) / 8000.0f * (0.3f + 2.0f * p[1]);
    (void)pulse;
    ui_disc(cx, cy, (int32_t)(r * (0.08f + 0.14f * p[3])) + 1, ink);
    for (v = 0; v < DRONE_N; v++) {
        float rr = r * (0.34f + (0.16f + 0.10f * p[0]) * (float)v), wob = r * 0.04f * (0.2f + p[1]);
        for (i = 0; i <= 32; i++) {
            float a = (float)i / 32.0f;
            ui_polar(cx, cy, rr + wob * fm_sin_turns(a * (float)(v + 2) + t * (float)(v + 1)), a, &x1, &y1);
            if (i)
                cv_line(x0, y0, x1, y1, v == DRONE_N - 1 ? ink : echo);
            x0 = x1;
            y0 = y1;
        }
    }
    for (i = 0; i < sats; i++) {                                  /* satellites on the outer ring */
        float rr = r * (0.34f + (0.16f + 0.10f * p[0]) * (float)(DRONE_N - 1));
        ui_polar(cx, cy, rr, (float)i / (float)(sats ? sats : 1) + t * 0.2f, &x1, &y1);
        ui_disc(x1, y1, (int32_t)(r * 0.05f) + 1, ink);
    }
}
