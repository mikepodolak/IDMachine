/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine SCAPE: the voice renderer. Its own unit (fm1.toml o2: -O2, where the unity build is -Os) and in RAM
 * (PLAT_RAM_CODE: out of the way of the flash's cache misses), so it calls nothing outside it: every helper here is
 * always_inline. Either core runs it, each with its own scratch (sv_ctx_t's tmp).
 *
 * A voice a block, in two passes: the oscillator (FM; VA: a saw/pulse pair or a saw and a sub; WT: two reads of the
 * table, warped) and, for VA and WT, the four-pole ladder, into the scratch; then the DC blocker, DRIVE, the envelope,
 * CRUSH, the fade of a stolen voice, and the mix into the block's buffers. */
#include "plat.h"
#include "../voice.h"

#define SV_INLINE static inline __attribute__((always_inline))
#define SR_F 44100.0f

SV_INLINE float sv_sin(float ph)         /* a sine, the phase in turns (core/dsp.h's dsp_sin) */
{
    float x = ph - (float)(int32_t)(ph + (ph >= 0.0f ? 0.5f : -0.5f)), y, a;
    a = x < 0.0f ? -x : x;
    y = x * (8.0f - 16.0f * a);
    a = y < 0.0f ? -y : y;
    return y * (0.775f + 0.225f * a);
}

SV_INLINE float sv_clip(float x)         /* a soft clip, tanh's shape to within a few %, one divide */
{
    if (x > 3.0f)
        return 1.0f;
    if (x < -3.0f)
        return -1.0f;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

SV_INLINE float sv_blep(float t, float dt)   /* the polyBLEP: a saw's step, smoothed */
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

SV_INLINE float sv_floor(float x)
{
    int32_t i = (int32_t)x;
    float f = (float)i;
    return f > x ? f - 1.0f : f;
}

SV_INLINE float sv_warp(uint32_t type, float a, float p)   /* WARP on the phase */
{
    if (type == W_BEND) {                /* the cycle bent towards its end */
        float k = 1.0f + a * 6.0f;
        return p * k / (1.0f + (k - 1.0f) * p);
    }
    if (type == W_SYNC) {
        float q = p * (1.0f + a * 6.0f);
        return q - sv_floor(q);
    }
    if (type == W_MIRROR) {
        float m = p < 0.5f ? 2.0f * p : 2.0f - 2.0f * p;
        return p + (m - p) * a;
    }
    return p;
}

SV_INLINE float sv_read(const int16_t *a, const int16_t *b, float ff, float ph)   /* two frames, between them */
{
    float x = ph * (float)WT_N, fx;
    uint32_t i0 = (uint32_t)x & (WT_N - 1u), i1 = (i0 + 1u) & (WT_N - 1u);
    float ya, yb;
    fx = x - (float)(int32_t)x;
    ya = (float)a[i0] + ((float)a[i1] - (float)a[i0]) * fx;
    yb = (float)b[i0] + ((float)b[i1] - (float)b[i0]) * fx;
    return (ya + (yb - ya) * ff) * (1.0f / 30000.0f);
}

PLAT_RAM_CODE void sv_render(voice_t *v, const sv_ctx_t *c)
{
    uint32_t i, n = c->n, s0 = v->start;
    float *tmp = c->tmp;
    float f, pm = c->pm;
    if (s0 >= n) {                       /* (it starts in a later block) */
        v->start = (uint16_t)(s0 - n);
        return;
    }
    /* ---- the oscillator (and the ladder) ---- */
    if (v->engine == E_FM) {
        float idx = v->index * c->timbre;
        for (i = s0; i < n; i++) {
            float m, y, v1, v2, v3;
            v->f += (v->ft - v->f) * v->kg;
            f = v->f * pm;
            m = sv_sin(v->p2 + v->fb * v->prev);
            v->prev = m;
            y = sv_sin(v->p1 + idx * (0.25f + 0.75f * v->ienv) * m);
            v->p2 += f * v->ratio;
            v->p1 += f;
            if (v->p2 >= 64.0f)          /* (phases kept small: float precision) */
                v->p2 -= 64.0f;
            if (v->p1 >= 64.0f)
                v->p1 -= 64.0f;
            v->ienv *= v->ki;
            v3 = y - v->ic2;             /* the low-pass */
            v1 = v->fa1 * v->ic1 + v->fa2 * v3;
            v2 = v->ic2 + v->fa2 * v->ic1 + v->fa3 * v3;
            v->ic1 = 2.0f * v1 - v->ic1;
            v->ic2 = 2.0f * v2 - v->ic2;
            tmp[i] = v2;
        }
    } else {
        float g = c->gcut, rk = v->res * 4.0f, rg = 1.0f + v->res * 1.2f;
        if (v->engine == E_WT) {
            float fpos = v->wpos + v->wmove * v->ienv + (c->timbre - 1.0f) * 0.5f, ff, a = v->wamt;
            uint32_t f0, f1, lv, ty = v->wtype, twin = v->det > 0.9f;
            const int16_t *ta, *tb, *sa, *sb;
            fpos = (fpos < 0.0f ? 0.0f : fpos > 1.0f ? 1.0f : fpos) * (float)(WT_FRAMES - 1u);
            f0 = (uint32_t)fpos;
            f1 = f0 + 1u < WT_FRAMES ? f0 + 1u : f0;
            ff = fpos - (float)f0;
            lv = v->f * pm * 48.0f > 0.45f ? 1u : 0u;
            ta = c->wt + (f0 * 2u + lv) * WT_N;
            tb = c->wt + (f1 * 2u + lv) * WT_N;
            sa = twin ? ta : c->wt + f0 * 2u * WT_N;   /* (the sub, an octave down: the full harmonics) */
            sb = twin ? tb : c->wt + f1 * 2u * WT_N;
            for (i = s0; i < n; i++) {
                float x, o2;
                v->f += (v->ft - v->f) * v->kg;
                f = v->f * pm;
                v->p1 += f;
                if (v->p1 >= 1.0f)
                    v->p1 -= 1.0f;
                v->p2 += f * v->det;
                if (v->p2 >= 1.0f)
                    v->p2 -= 1.0f;
                x = sv_read(ta, tb, ff, sv_warp(ty, a, v->p1));
                o2 = sv_read(sa, sb, ff, sv_warp(ty, a, v->p2));
                x = (x + o2 * (twin ? 1.0f : 0.6f)) * 0.5f;
                if (ty == W_FOLD)        /* FOLD: the output folded */
                    x = sv_sin(x * (0.25f + a * 1.6f));
                v->ienv *= v->ki;
                x = sv_clip(x * 1.4f - rk * v->y4);   /* the ladder: four poles, driven */
                v->y1 += g * (x - v->y1);
                v->y2 += g * (v->y1 - v->y2);
                v->y3 += g * (v->y2 - v->y3);
                v->y4 += g * (v->y3 - v->y4);
                tmp[i] = v->y4 * rg;
            }
        } else {
            float w = v->wave, pw = w < 0.5f ? 0.5f : 0.5f - (w - 0.5f) * 0.84f, ms, mp;
            uint32_t twin = v->det > 0.9f;
            pw += (c->timbre - 1.0f) * 0.3f;
            pw = pw < 0.06f ? 0.06f : pw > 0.94f ? 0.94f : pw;
            ms = w < 0.5f ? 1.0f - w * 2.0f : 0.0f;   /* the saw's share, the pulse's */
            mp = w < 0.5f ? w * 2.0f : 1.0f;
            for (i = s0; i < n; i++) {
                float saw, s2, p, x, o2;
                v->f += (v->ft - v->f) * v->kg;
                f = v->f * pm;
                v->p1 += f;
                if (v->p1 >= 1.0f)
                    v->p1 -= 1.0f;
                saw = 2.0f * v->p1 - 1.0f - sv_blep(v->p1, f);
                p = v->p1 + pw;
                if (p >= 1.0f)
                    p -= 1.0f;
                s2 = 2.0f * p - 1.0f - sv_blep(p, f);
                x = saw * ms + (saw - s2) * mp;
                v->p2 += f * v->det;     /* the second: a detuned twin (poly) or a square an octave down (mono) */
                if (v->p2 >= 1.0f)
                    v->p2 -= 1.0f;
                o2 = twin ? 2.0f * v->p2 - 1.0f - sv_blep(v->p2, f * v->det) : (v->p2 < 0.5f ? 0.6f : -0.6f);
                x = (x + o2) * 0.5f;
                v->ienv *= v->ki;
                x = sv_clip(x * 1.4f - rk * v->y4);   /* the ladder: four poles, driven */
                v->y1 += g * (x - v->y1);
                v->y2 += g * (v->y1 - v->y2);
                v->y3 += g * (v->y2 - v->y3);
                v->y4 += g * (v->y3 - v->y4);
                tmp[i] = v->y4 * rg;
            }
        }
    }
    /* ---- the DC blocker, DRIVE, the envelope, CRUSH, the mix ---- */
    {
        float dr = v->drive, dk = (1.0f + dr * 0.08f) / (1.0f + dr * 0.25f) * 1.6f, q = 0.0f, gn = v->gain;
        float *ol = c->ol, *or_ = c->or_, *fd = c->fd, *fr = c->fr, sd = c->sd, sr = c->sr, pl = v->pl, pr = v->pr;
        uint32_t crush = v->hold > 1u || v->qbits;
        if (v->qbits)
            q = (float)(1u << v->qbits) * 4.0f;
        for (i = s0; i < n; i++) {
            float y = tmp[i], hp;
            hp = y - v->hpx + 0.9972f * v->hpy;
            v->hpx = y;
            v->hpy = hp;
            y = hp;
            if (dr > 0.0f)               /* DRIVE: into a hard knee, the level kept */
                y = sv_clip(y * (1.0f + dr)) * dk;
            if (i == c->rel && v->stage < 2u)
                v->stage = 2;
            if (v->stage == 0u) {
                v->amp += (1.05f - v->amp) * v->ka;
                if (v->amp >= 1.0f) {
                    v->amp = 1.0f;
                    v->stage = 1;
                }
            } else if (v->stage == 1u)
                v->amp = v->sus + (v->amp - v->sus) * v->kd;
            else
                v->amp *= v->kr;
            y *= v->amp * gn;
            if (crush) {                 /* CRUSH: held, then fewer bits */
                if (v->holdc == 0u)
                    v->held = q > 0.0f ? (float)(int32_t)(y * q) / q : y;
                if (++v->holdc >= v->hold)
                    v->holdc = 0;
                y = v->held;
            }
            y += v->dc;
            v->dc *= 0.985f;
            v->last = y;
            ol[i] += y * pl;
            or_[i] += y * pr;
            fd[i] += y * sd;
            fr[i] += y * sr;
        }
    }
    v->start = 0;
    if (v->stage == 2u && v->amp < 0.0005f)
        v->on = 0;
}
