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
static uint32_t dsp_stamp;               /* every hit's number (bank_hit): a voice keeps its own, to choke the old */

/* (0.32) the CPU monitor: the render's time (plat_ticks24's) each bus's voices took. Each engine's loop charges a voice's
 * time to its bus (dsp_cost_to as it starts one); what is no voice's goes to DSP_NBUS. The app reads and zeroes it.
 * On with DSP_COST_ON (PULSE's bank.c); otherwise it is nothing */
#ifdef DSP_COST_ON
static uint32_t dsp_cost[DSP_NBUS + 1], dsp_cost_t0;
static uint8_t dsp_cost_bus = DSP_NBUS;
static inline void dsp_cost_to(uint32_t bus)
{
    uint32_t now = plat_ticks24();
    dsp_cost[dsp_cost_bus] += now - dsp_cost_t0;
    dsp_cost_t0 = now;
    dsp_cost_bus = (uint8_t)(bus < DSP_NBUS ? bus : DSP_NBUS);
}
#else
static inline void dsp_cost_to(uint32_t bus) { (void)bus; }
#endif

/* sin(2 pi ph), any ph: a parabola, corrected (error under 0.1 %, -60 dB): cheap enough for every operator of every
 * voice, where fm_sin_turns' 13th-degree fit costs several times as much */
static inline float dsp_sin(float ph)
{
    float x = ph - (float)(int32_t)(ph + (ph >= 0.0f ? 0.5f : -0.5f)), y, a;
    a = x < 0.0f ? -x : x;
    y = x * (8.0f - 16.0f * a);
    a = y < 0.0f ? -y : y;
    return y * (0.775f + 0.225f * a);
}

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
/* its coefficients, worked out once for a g and k (svf_tick: no divide a sample; svf_run: one) */
typedef struct {
    float a1, a2, a3, k;
} svf_c_t;
static inline svf_c_t svf_coef(float g, float k)
{
    svf_c_t c;
    c.a1 = 1.0f / (1.0f + g * (g + k));
    c.a2 = g * c.a1;
    c.a3 = g * c.a2;
    c.k = k;
    return c;
}
static inline svf_out_t svf_tick(svf_t *f, float x, const svf_c_t *c)
{
    svf_out_t o;
    float v3 = x - f->ic2, v1 = c->a1 * f->ic1 + c->a2 * v3, v2 = f->ic2 + c->a2 * f->ic1 + c->a3 * v3;
    f->ic1 = 2.0f * v1 - f->ic1;
    f->ic2 = 2.0f * v2 - f->ic2;
    o.lp = v2;
    o.bp = v1;
    o.hp = x - c->k * v1 - v2;
    return o;
}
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
