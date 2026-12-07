/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* Small DSP pieces the instruments share: noise, a state-variable filter, note frequencies. Floats; static inline. */
#pragma once

#define SR 44100.0f

static inline float dsp_note_f(float note) { return 440.0f * fm_exp2f((note - 69.0f) / 12.0f); }   /* Hz */

static inline float dsp_noise(uint32_t *s)                   /* white, -1..1 */
{
    *s = *s * 1664525u + 1013904223u;
    return (float)(int32_t)*s * (1.0f / 2147483648.0f);
}

/* the buses a voice renders into: bus_l[b], bus_r[b], set by the app before each render (PULSE: a track each; SCAPE:
 * all its output). A hit goes to dsp_bus, set by the caller just before it. */
#define DSP_NBUS 9
static float *bus_l[DSP_NBUS], *bus_r[DSP_NBUS];
static uint8_t dsp_bus;

static const float DSP_ZERO4[4] = {0.0f, 0.0f, 0.0f, 0.0f};   /* no hidden params: an engine's plain voice */

/* a falling exponential's factor a sample, for a time constant in seconds */
static inline float dsp_fall(float secs) { return fm_expf(-1.0f / (secs * SR)); }

/* the trapezoidal state-variable filter (Zavalishin): g from the cutoff, k = 1/Q; low, band and high at once */
typedef struct {
    float ic1, ic2;
} svf_t;
typedef struct {
    float lp, bp, hp;
} svf_out_t;
static inline float svf_g(float hz) { return fm_tanf(3.14159265f * fm_clampf(hz, 20.0f, 18000.0f) / SR); }
static inline svf_out_t svf_run(svf_t *f, float x, float g, float k)
{
    svf_out_t o;
    float a1 = 1.0f / (1.0f + g * (g + k)), a2 = g * a1, a3 = g * a2;
    float v3 = x - f->ic2, v1 = a1 * f->ic1 + a2 * v3, v2 = f->ic2 + a2 * f->ic1 + a3 * v3;
    f->ic1 = 2.0f * v1 - f->ic1;
    f->ic2 = 2.0f * v2 - f->ic2;
    o.lp = v2;
    o.bp = v1;
    o.hp = x - k * v1 - v2;
    return o;
}
