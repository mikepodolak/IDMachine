/* IDMachine PULSE: FM LAB, a sound study for a deeper voice (0.18 prototype; not the firmware).
 *
 * Two engines, each with its parameters in plain units, every one of them lockable a step (a step can carry a whole
 * sound of its own, as on FMS): FM DRUM (a 2-operator pair: a fractional ratio, an index with its own decay and
 * sustain, feedback, a pitch sweep, a parallel mode; with a filtered noise layer and a click) and NOISE (white, a
 * short-loop LFSR, six-oscillator metal, crackle; through a resonant filter with a sweep). A little sequencer (rings
 * of any length at any speed, per-step locks, ratchets, chance) drives them through the firmware's own delay, reverb
 * and master, and writes WAVs: a tour of sounds and two loops.
 *
 *   cc -O2 -I base/include -I core -o fmlab tools/proto/fmlab.c -lm && ./fmlab outdir
 *
 * Copyright (C) 2026 Mike Podolak. MIT. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define PLAT_POOL
#define APP_BLOCK 64
#include "fastmath.h"
#include "dsp.h"
#include "fxbus.c"

/* ------------------------------------------------------------------------------------------- the sounds --- */
enum { E_FM, E_NOISE };
enum { NZ_WHITE, NZ_LFSR, NZ_METAL, NZ_CRACKLE };
typedef struct {
    int eng;
    /* FM DRUM */
    float note, ratio, detune, index, idx_dec, idx_sus, fb, sweep, sweep_t, amp_a, amp_h, amp_d;
    float noise, noise_d, noise_f, noise_q, click, drive;
    int parallel, noise_hp;
    /* NOISE */
    int ntype;
    float pitch, freq, q, fsweep, fsweep_t, nhp;
    /* both */
    float level, pan, dly, rev;
} snd_t;

static snd_t fm_default(void)
{
    snd_t s;
    memset(&s, 0, sizeof s);
    s.eng = E_FM;
    s.note = 36;
    s.ratio = 1.0f;
    s.index = 1.0f;
    s.idx_dec = 0.05f;
    s.sweep_t = 0.03f;
    s.amp_d = 0.3f;
    s.noise_d = 0.05f;
    s.noise_f = 3000;
    s.noise_q = 1.0f;
    s.level = 0.8f;
    return s;
}
static snd_t nz_default(void)
{
    snd_t s;
    memset(&s, 0, sizeof s);
    s.eng = E_NOISE;
    s.pitch = 60;
    s.freq = 8000;
    s.q = 0.7f;
    s.amp_d = 0.06f;
    s.fsweep_t = 0.05f;
    s.level = 0.6f;
    return s;
}

/* ------------------------------------------------------------------------------------------- a voice --- */
typedef struct {
    int on;
    snd_t s;
    float t, pc, pm, prev, vel, gain;
    uint32_t rng, lfsr;
    float mph[6], held, crk;
    svf_t nf, nf2;
} voice_t;

static float lfsr_step(voice_t *v)       /* a short LFSR (7 bits): a gritty, pitched noise */
{
    uint32_t b = ((v->lfsr >> 0) ^ (v->lfsr >> 1)) & 1u;
    v->lfsr = (v->lfsr >> 1) | (b << 6);
    return (v->lfsr & 1u) ? 1.0f : -1.0f;
}

static void voice_render(voice_t *v, float *l, float *r, int n)
{
    const snd_t *s = &v->s;
    float gl = cosf((s->pan + 1.0f) * 0.785398f) * 1.4142f, gr = sinf((s->pan + 1.0f) * 0.785398f) * 1.4142f;
    int i;
    for (i = 0; i < n && v->on; i++) {
        float t = v->t, a, x = 0.0f;
        a = t < s->amp_a ? t / (s->amp_a > 1e-5f ? s->amp_a : 1e-5f)
          : t < s->amp_a + s->amp_h ? 1.0f : expf(-(t - s->amp_a - s->amp_h) * 6.9f / s->amp_d);
        if (s->eng == E_FM) {
            float semis = s->sweep * expf(-t / (s->sweep_t > 1e-4f ? s->sweep_t : 1e-4f));
            float fc = dsp_note_f(s->note + semis), fmod = fc * s->ratio * (1.0f + s->detune * 0.01f);
            float idx = s->index * (s->idx_sus + (1.0f - s->idx_sus) * expf(-t / (s->idx_dec > 1e-4f ? s->idx_dec : 1e-4f)));
            float m = dsp_sin(v->pm + s->fb * v->prev * 0.16f), c;
            v->prev = m;
            if (s->parallel)
                c = 0.6f * dsp_sin(v->pc) + 0.6f * idx * 0.25f * m;
            else
                c = dsp_sin(v->pc + idx * m * 0.16f);
            v->pc += fc / SR;
            v->pm += fmod / SR;
            v->pc -= (float)(int)v->pc;
            v->pm -= (float)(int)v->pm;
            x = c * a;
            if (s->noise > 0.0f) {       /* the noise layer: its own decay, band- or high-passed */
                float nz = dsp_noise(&v->rng), ne = expf(-t / s->noise_d);
                svf_out_t o = svf_run(&v->nf, nz, svf_g(s->noise_f), 1.0f / s->noise_q);
                x += (s->noise_hp ? o.hp : o.bp * 1.6f) * s->noise * ne;
            }
            if (s->click > 0.0f)        /* a click: a millisecond of bright noise */
                x += dsp_noise(&v->rng) * s->click * expf(-t / 0.0012f);
            if (s->drive > 0.0f)
                x = tanhf(x * (1.0f + s->drive * 5.0f)) / (1.0f + s->drive * 1.5f);
        } else {
            float src = 0.0f, f;
            float fs = s->freq * exp2f(s->fsweep * expf(-t / (s->fsweep_t > 1e-4f ? s->fsweep_t : 1e-4f)) / 12.0f);
            svf_out_t o;
            switch (s->ntype) {
            case NZ_WHITE:
                src = dsp_noise(&v->rng);
                break;
            case NZ_LFSR: {              /* clocked at the pitch: a held step */
                f = dsp_note_f(s->pitch) * 8.0f / SR;
                v->crk += f;
                while (v->crk >= 1.0f) {
                    v->crk -= 1.0f;
                    v->held = lfsr_step(v);
                }
                src = v->held;
                break;
            }
            case NZ_METAL: {             /* six squares at the 808's ratios: a cymbal's metal, not a bell */
                static const float R[6] = {1.0f, 1.4471f, 1.6170f, 1.9265f, 2.5028f, 2.6637f};
                int k;
                for (k = 0; k < 6; k++) {
                    v->mph[k] += dsp_note_f(s->pitch) * R[k] / SR;
                    v->mph[k] -= (float)(int)v->mph[k];
                    src += v->mph[k] < 0.5f ? 0.3f : -0.3f;
                }
                break;
            }
            default:                     /* crackle: sparse impulses */
                if ((dsp_noise(&v->rng) + 1.0f) * 0.5f < dsp_note_f(s->pitch) / SR * 4.0f)
                    v->held = dsp_noise(&v->rng) > 0.0f ? 1.0f : -1.0f;
                else
                    v->held *= 0.6f;
                src = v->held;
                break;
            }
            o = svf_run(&v->nf, src, svf_g(fs), 1.0f / s->q);
            x = (s->nhp > 0.5f ? o.hp : o.bp * 1.5f) * a;
            if (s->nhp > 0.5f) {         /* (high-pass: a second pole, crisper) */
                svf_out_t o2 = svf_run(&v->nf2, x, svf_g(fs * 0.7f), 1.2f);
                x = o2.hp;
            }
            if (s->drive > 0.0f)
                x = tanhf(x * (1.0f + s->drive * 5.0f)) / (1.0f + s->drive * 1.5f);
        }
        x *= s->level * v->vel;
        l[i] += x * gl;
        r[i] += x * gr;
        fx_snd_d[i] += x * s->dly;
        fx_snd_r[i] += x * s->rev;
        v->t += 1.0f / SR;
        if (t > s->amp_a + s->amp_h + s->amp_d * 1.6f && (s->eng != E_FM || s->noise == 0.0f || t > s->noise_d * 8))
            v->on = 0;
    }
}

/* ------------------------------------------------------------------------------------------- the sequencer --- */
#define NT 8
#define MAXV 4
typedef struct {
    int on, ratchet, has;
    float chance, vel, pitch;            /* pitch: semitones on the sound's note or pitch */
    snd_t lock;                          /* has: this step's whole sound in place of the track's */
} step_t;
typedef struct {
    snd_t s;
    int steps;
    float turns;                         /* turns a bar */
    float swing;                         /* odd steps late, a fraction of a step */
    step_t st[16];
    voice_t v[MAXV];
    int nv;
    float rnd_pitch;                     /* an S+H on pitch at each hit, +- semitones */
    float rnd_dec;                       /* an S+H on the decay, a fraction either way */
} track_t;

static track_t T[NT];
static float bpm = 120.0f;
static uint32_t seed = 12345u;
static float frand(void) { return (dsp_noise(&seed) + 1.0f) * 0.5f; }

static void hit(track_t *k, const step_t *st)
{
    voice_t *v = &k->v[k->nv++ % MAXV];
    memset(v, 0, sizeof *v);
    v->on = 1;
    v->s = st->has ? st->lock : k->s;
    v->s.note += st->pitch + (k->rnd_pitch ? (frand() * 2.0f - 1.0f) * k->rnd_pitch : 0.0f);
    v->s.pitch += st->pitch;
    if (k->rnd_dec)
        v->s.amp_d *= 1.0f + (frand() * 2.0f - 1.0f) * k->rnd_dec;
    v->vel = st->vel > 0.0f ? st->vel : 1.0f;
    v->rng = seed ^ (uint32_t)(k - T) * 7919u;
    v->lfsr = 0x5Bu;
}

/* the rings: each step's place in its turn; the hits in a block fire at their sample */
typedef struct {
    float when;
    int t, k, rep;
} ev_t;

static void render(const char *path, float bars, fx_par_t *fp)
{
    uint32_t total = (uint32_t)(bars * 240.0f / bpm * SR) + (uint32_t)(SR * 3.0f), at, i;
    int16_t *out = malloc(total * 4u);
    float spb = 240.0f / bpm * SR;      /* samples a bar */
    float lim = 1.0f;
    double lim_sum = 0;
    long lim_n = 0;
    FILE *f;
    memset(&fxb, 0, sizeof fxb);
    fxb.rsize = fp->size;
    fxb.dpos = fp->dly_frames;
    for (at = 0; at < total; at += APP_BLOCK) {
        float L[APP_BLOCK] = {0}, R[APP_BLOCK] = {0};
        int t, j;
        memset(fx_snd_d, 0, sizeof fx_snd_d);
        memset(fx_snd_r, 0, sizeof fx_snd_r);
        for (t = 0; t < NT; t++) {      /* hits in this block: fired at their sample (render from there) */
            track_t *k = &T[t];
            if (!k->steps)
                continue;
            for (j = 0; j < APP_BLOCK; j++) {
                float s0 = (float)(at + j), bar = s0 / spb;
                if (bar >= bars)
                    break;
                {
                    float ph = bar * k->turns, frac = ph - floorf(ph), pos = frac * (float)k->steps;
                    float prevph = (s0 - 1.0f) / spb * k->turns, pf = prevph - floorf(prevph);
                    float ppos = pf * (float)k->steps;
                    int sk;
                    for (sk = 0; sk < k->steps; sk++) {
                        step_t *st = &k->st[sk];
                        float x = (float)sk + ((sk & 1) ? k->swing : 0.0f);
                        int r, nr = st->ratchet > 1 ? st->ratchet : 1;
                        if (!st->on)
                            continue;
                        for (r = 0; r < nr; r++) {
                            float xr = x + (float)r / (float)nr;
                            int crossed = (ppos < xr && pos >= xr) || (pos < ppos && (xr > ppos || xr <= pos));
                            if (crossed && (st->chance <= 0.0f || frand() < st->chance)) {
                                float buf_l[APP_BLOCK] = {0}, buf_r[APP_BLOCK] = {0};
                                hit(k, st);
                                (void)buf_l;
                                (void)buf_r;
                                /* (the voice starts at sample j: render its first part from there) */
                                {
                                    voice_t *v = &k->v[(k->nv - 1) % MAXV];
                                    float tl[APP_BLOCK] = {0}, tr[APP_BLOCK] = {0};
                                    float sd[APP_BLOCK], sr2[APP_BLOCK];
                                    int q;
                                    memcpy(sd, fx_snd_d, sizeof sd);
                                    memcpy(sr2, fx_snd_r, sizeof sr2);
                                    memset(fx_snd_d, 0, sizeof fx_snd_d);
                                    memset(fx_snd_r, 0, sizeof fx_snd_r);
                                    voice_render(v, tl, tr, APP_BLOCK - j);
                                    for (q = 0; q < APP_BLOCK - j; q++) {
                                        L[j + q] += tl[q];
                                        R[j + q] += tr[q];
                                        sd[j + q] += fx_snd_d[q];
                                        sr2[j + q] += fx_snd_r[q];
                                    }
                                    memcpy(fx_snd_d, sd, sizeof sd);
                                    memcpy(fx_snd_r, sr2, sizeof sr2);
                                    v->on |= 2;   /* (rendered this block already) */
                                }
                            }
                        }
                    }
                }
            }
        }
        for (t = 0; t < NT; t++) {      /* every voice sounding: this block */
            int q;
            for (q = 0; q < MAXV; q++) {
                voice_t *v = &T[t].v[q];
                if (v->on & 2) {
                    v->on &= 1;
                    continue;
                }
                if (v->on)
                    voice_render(v, L, R, APP_BLOCK);
            }
        }
        fx_render(L, R, APP_BLOCK, fp, 1);
        for (j = 0; j < APP_BLOCK && at + (uint32_t)j < total; j++) {   /* the firmware's master (0.18) */
            float l = L[j] * 0.5f * 1.25f, r = R[j] * 0.5f * 1.25f, a = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
            float k = a > 0.72f ? 0.72f / a : 1.0f, y;
            lim += (k - lim) * (k < lim ? 0.35f : 0.00025f);
            lim_sum += lim;
            lim_n++;
            l *= lim;
            r *= lim;
            y = fabsf(l);
            if (y > 0.8f)
                l = (l < 0 ? -1.0f : 1.0f) * (0.8f + 0.18f * tanhf((y - 0.8f) / 0.18f));
            y = fabsf(r);
            if (y > 0.8f)
                r = (r < 0 ? -1.0f : 1.0f) * (0.8f + 0.18f * tanhf((y - 0.8f) / 0.18f));
            out[2 * (at + (uint32_t)j)] = (int16_t)(l * 32000.0f);
            out[2 * (at + (uint32_t)j) + 1] = (int16_t)(r * 32000.0f);
        }
    }
    f = fopen(path, "wb");
    {
        uint32_t bytes = total * 4u, v32;
        uint16_t v16;
        fwrite("RIFF", 1, 4, f);
        v32 = 36u + bytes;
        fwrite(&v32, 4, 1, f);
        fwrite("WAVEfmt ", 1, 8, f);
        v32 = 16;
        fwrite(&v32, 4, 1, f);
        v16 = 1;
        fwrite(&v16, 2, 1, f);
        v16 = 2;
        fwrite(&v16, 2, 1, f);
        v32 = 44100;
        fwrite(&v32, 4, 1, f);
        v32 = 44100 * 4;
        fwrite(&v32, 4, 1, f);
        v16 = 4;
        fwrite(&v16, 2, 1, f);
        v16 = 16;
        fwrite(&v16, 2, 1, f);
        fwrite("data", 1, 4, f);
        fwrite(&bytes, 4, 1, f);
        fwrite(out, 4, total, f);
    }
    fclose(f);
    free(out);
    for (i = 0; i < NT; i++)
        memset(T[i].v, 0, sizeof T[i].v);
    printf("fmlab: %s (%.1f s), limiter at %.1f dB on average\n", path, (double)total / SR,
           20.0 * log10(lim_sum / (double)(lim_n ? lim_n : 1)));
}

static fx_par_t bus(float dly_bars, float fb, float tone_hz, float spread, float size, float decay, float damp_hz)
{
    fx_par_t p;
    p.dly_frames = dly_bars * 240.0f / bpm * FX_SR;
    while (p.dly_frames > (float)(FX_DLY_MAX - 4u))
        p.dly_frames *= 0.5f;
    p.fb = fb;
    p.tone = 1.0f - expf(-6.2832f * tone_hz / FX_SR);
    p.spread = spread;
    p.size = size;
    p.decay = decay;
    p.damp = 1.0f - expf(-6.2832f * damp_hz / FX_SR);
    p.d2r = 0.2f;
    return p;
}

static void clear(void) { memset(T, 0, sizeof T); }
static void pat(track_t *k, int steps, float turns, const char *hits)   /* hits: 'x' on, 'g' ghost (soft), '.' off */
{
    int i;
    k->steps = steps;
    k->turns = turns;
    for (i = 0; i < steps && hits[i]; i++) {
        k->st[i].on = hits[i] != '.';
        k->st[i].vel = hits[i] == 'g' ? 0.45f : hits[i] == 'o' ? 0.75f : 1.0f;
    }
}

/* ------------------------------------------------------------------------------------------- the sounds --- */
static snd_t K_DULL(void)                /* a dull, short kick: little sweep, no boom */
{
    snd_t s = fm_default();
    s.note = 33; s.ratio = 1.0f; s.index = 1.2f; s.idx_dec = 0.012f; s.sweep = 18; s.sweep_t = 0.018f;
    s.amp_d = 0.22f; s.click = 0.25f; s.level = 1.0f;
    return s;
}
static snd_t K_GRIT(void)                /* a kick with a feedback grain in its attack */
{
    snd_t s = K_DULL();
    s.fb = 0.9f; s.index = 2.2f; s.idx_dec = 0.02f; s.drive = 0.25f; s.amp_d = 0.3f; s.sweep = 24;
    return s;
}
static snd_t SN_FM(void)                 /* a snare: an inharmonic pair, a snapped noise */
{
    snd_t s = fm_default();
    s.note = 50; s.ratio = 1.41f; s.index = 3.0f; s.idx_dec = 0.02f; s.sweep = 7; s.sweep_t = 0.01f;
    s.amp_d = 0.09f; s.noise = 0.9f; s.noise_d = 0.07f; s.noise_f = 4200; s.noise_q = 0.8f; s.click = 0.4f; s.level = 0.8f;
    return s;
}
static snd_t SN_DRY(void)                /* a dry, papery snare: mostly noise, a short body */
{
    snd_t s = SN_FM();
    s.index = 1.0f; s.amp_d = 0.045f; s.noise = 1.2f; s.noise_d = 0.06f; s.noise_f = 3400; s.noise_q = 0.6f;
    s.drive = 0.2f;
    return s;
}
static snd_t RIM_FM(void)                /* a rim: a high, short, inharmonic tick */
{
    snd_t s = fm_default();
    s.note = 76; s.ratio = 3.53f; s.index = 2.0f; s.idx_dec = 0.006f; s.amp_d = 0.025f; s.click = 0.3f; s.level = 0.7f;
    return s;
}
static snd_t HAT_NZ(void)                /* a closed hat: high-passed metal, very short */
{
    snd_t s = nz_default();
    s.ntype = NZ_METAL; s.pitch = 70; s.freq = 9000; s.q = 0.9f; s.nhp = 1; s.amp_d = 0.035f; s.level = 0.55f;
    return s;
}
static snd_t TICK_NZ(void)               /* a noise tick: a click of white through a bandpass */
{
    snd_t s = nz_default();
    s.ntype = NZ_WHITE; s.freq = 6500; s.q = 2.5f; s.amp_d = 0.012f; s.level = 0.6f;
    return s;
}
static snd_t GRIT_NZ(void)               /* a short-loop LFSR: gritty, pitched noise (the 8-bit kind) */
{
    snd_t s = nz_default();
    s.ntype = NZ_LFSR; s.pitch = 64; s.freq = 3000; s.q = 1.2f; s.amp_d = 0.05f; s.level = 0.45f;
    return s;
}
static snd_t CRK_NZ(void)                /* crackle: a dusty, sparse texture */
{
    snd_t s = nz_default();
    s.ntype = NZ_CRACKLE; s.pitch = 90; s.freq = 2500; s.q = 0.8f; s.amp_d = 0.25f; s.level = 0.6f;
    return s;
}
static snd_t MTL_FM(void)                /* metal that isn't a steel drum: high ratio, feedback noise, short */
{
    snd_t s = fm_default();
    s.note = 64; s.ratio = 7.13f; s.index = 4.0f; s.idx_dec = 0.04f; s.idx_sus = 0.2f; s.fb = 1.4f;
    s.amp_d = 0.08f; s.level = 0.45f; s.noise = 0.2f; s.noise_d = 0.03f; s.noise_f = 7000; s.noise_hp = 1;
    return s;
}
static snd_t CLANK_FM(void)              /* a clank: two inharmonic partials struck, damped fast */
{
    snd_t s = fm_default();
    s.note = 57; s.ratio = 2.76f; s.index = 2.6f; s.idx_dec = 0.03f; s.fb = 0.5f; s.amp_d = 0.06f; s.click = 0.3f;
    s.level = 0.5f;
    return s;
}
static snd_t BLIP_FM(void)               /* a bleep: integer ratio, a quick index fall: a pitched, clean tone */
{
    snd_t s = fm_default();
    s.note = 72; s.ratio = 2.0f; s.index = 1.6f; s.idx_dec = 0.05f; s.amp_d = 0.15f; s.level = 0.4f;
    return s;
}
static snd_t BASS_FM(void)               /* a bass: ratio 1, an index that falls slowly, a little feedback */
{
    snd_t s = fm_default();
    s.note = 33; s.ratio = 1.0f; s.index = 2.4f; s.idx_dec = 0.12f; s.idx_sus = 0.15f; s.fb = 0.4f;
    s.amp_a = 0.002f; s.amp_h = 0.05f; s.amp_d = 0.35f; s.level = 0.7f; s.drive = 0.15f;
    return s;
}
static snd_t PAD_FM(void)                /* a tone: parallel (the two mixed), a slow attack, long */
{
    snd_t s = fm_default();
    s.note = 60; s.ratio = 1.5f; s.index = 0.8f; s.idx_dec = 0.6f; s.idx_sus = 0.6f; s.parallel = 1;
    s.amp_a = 0.04f; s.amp_h = 0.1f; s.amp_d = 1.4f; s.level = 0.35f;
    return s;
}
static snd_t TOM_FM(void)                /* a tom: a sweep, a ratio near 1, a woody index */
{
    snd_t s = fm_default();
    s.note = 45; s.ratio = 1.02f; s.index = 1.4f; s.idx_dec = 0.03f; s.sweep = 9; s.sweep_t = 0.05f; s.amp_d = 0.25f;
    s.click = 0.15f; s.level = 0.6f;
    return s;
}

/* ------------------------------------------------------------------------------------------- the tour --- */
static void tour(const char *dir)
{
    static snd_t (*const S[])(void) = {K_DULL, K_GRIT, SN_FM, SN_DRY, RIM_FM, HAT_NZ, TICK_NZ, GRIT_NZ,
                                       CRK_NZ, MTL_FM, CLANK_FM, TOM_FM, BLIP_FM, BASS_FM, PAD_FM};
    int i, n = (int)(sizeof S / sizeof S[0]);
    char path[256];
    fx_par_t fp;
    clear();
    bpm = 120;
    for (i = 0; i < n; i++) {           /* each sound a bar: four hits, the last varied (a lock) */
        track_t *k = &T[i % NT];
        (void)k;
    }
    /* one track, the sounds in turn: track 0 plays bar i's sound */
    for (i = 0; i < n; i++) {
        clear();
        T[0].s = S[i]();
        pat(&T[0], 8, 1.0f, "x.x.x.xo");
        T[0].st[7].has = 1;
        T[0].st[7].lock = S[i]();
        T[0].st[7].lock.index *= 1.8f;  /* (the last: a locked variation, its index up, its decay longer) */
        T[0].st[7].lock.amp_d *= 1.6f;
        T[0].st[7].lock.freq *= 1.3f;
        fp = bus(3.0f / 16.0f, 0.3f, 3000, 0.8f, 0.7f, 1.2f, 6000);
        snprintf(path, sizeof path, "%s/tour_%02d.wav", dir, i + 1);
        render(path, 1.0f, &fp);
    }
}

/* ------------------------------------------------------------------------------------------- loop 1 --- */
static void loop_mech(const char *dir)   /* machine funk: polymeters, locks every few steps, little tone */
{
    char path[256];
    fx_par_t fp;
    clear();
    bpm = 96;
    seed = 777;
    T[0].s = K_DULL();                     pat(&T[0], 16, 1, "x..x......x...g.");
    T[0].swing = 0.12f;
    T[1].s = SN_DRY();                     pat(&T[1], 16, 1, "....x..g....x..o");
    T[1].st[15].ratchet = 2;               T[1].st[15].chance = 0.5f;
    T[1].s.rev = 0.12f;
    T[2].s = CLANK_FM();                   pat(&T[2], 11, 1, "x..x...x...");
    T[2].rnd_pitch = 5;                    T[2].s.dly = 0.25f;           T[2].s.pan = -0.4f;
    T[3].s = TOM_FM();                     pat(&T[3], 13, 1.5f, "x.x..x..x.x..");
    T[3].rnd_pitch = 4;                    T[3].rnd_dec = 0.5f;          T[3].s.rev = 0.15f; T[3].s.pan = 0.3f;
    T[4].s = HAT_NZ();                     pat(&T[4], 16, 1, "..x.ox.gx.ox..xg");
    T[4].swing = -0.1f;                    T[4].s.pan = 0.25f;           T[4].rnd_dec = 0.6f;
    T[4].st[14].has = 1;                   T[4].st[14].lock = HAT_NZ();  T[4].st[14].lock.amp_d = 0.18f;
    T[5].s = BASS_FM();                    pat(&T[5], 16, 1, "x..x....x..x..o.");
    T[5].st[8].pitch = -2;                 T[5].st[11].pitch = 3;        T[5].st[14].pitch = -5;
    T[6].s = GRIT_NZ();                    pat(&T[6], 9, 2.0f / 3.0f, "x...x....");
    T[6].s.dly = 0.3f;                     T[6].s.pan = -0.6f;           T[6].rnd_pitch = 12;
    T[7].s = PAD_FM();                     pat(&T[7], 16, 0.5f, "x.....x....x....");
    T[7].st[6].pitch = -2;                 T[7].st[11].pitch = 3;        T[7].s.rev = 0.5f; T[7].s.dly = 0.2f;
    fp = bus(3.0f / 16.0f, 0.45f, 2200, 0.85f, 0.85f, 3.0f, 3500);
    snprintf(path, sizeof path, "%s/loop_mech.wav", dir);
    render(path, 8.0f, &fp);
}

/* ------------------------------------------------------------------------------------------- loop 2 --- */
static void loop_drill(const char *dir)  /* drill: breaks, rolls, a snare that keeps changing its sound */
{
    char path[256];
    fx_par_t fp;
    int i;
    clear();
    bpm = 172;
    seed = 4242;
    T[0].s = K_GRIT();                     pat(&T[0], 16, 1, "x.........x..g..");
    T[0].st[13].chance = 0.5f;
    T[1].s = SN_FM();                      pat(&T[1], 16, 1, "....x..g.g..x..x");
    T[1].st[15].ratchet = 3;               T[1].s.rev = 0.08f;
    T[1].st[9].has = 1;                    T[1].st[9].lock = SN_DRY();   /* (a step its own snare) */
    T[2].s = SN_DRY();                     pat(&T[2], 16, 2, ".x..xx..x...xx..");
    for (i = 0; i < 16; i++)
        T[2].st[i].chance = 0.55f;
    T[2].st[5].ratchet = 4;                T[2].st[13].ratchet = 3;      T[2].s.pan = 0.3f; T[2].s.level = 0.5f;
    T[2].rnd_pitch = 7;
    T[3].s = HAT_NZ();                     pat(&T[3], 16, 2, "x.x.x.x.x.x.x.xo");
    T[3].st[14].ratchet = 3;               T[3].s.level = 0.4f;          T[3].rnd_dec = 0.5f;
    T[4].s = TICK_NZ();                    pat(&T[4], 7, 3, "x..x...");
    for (i = 0; i < 7; i++)
        T[4].st[i].chance = 0.5f;
    T[4].s.dly = 0.35f;                    T[4].s.pan = -0.5f;
    T[5].s = BASS_FM();                    pat(&T[5], 16, 1, "x..x..x...x..x..");
    T[5].st[3].pitch = 12;                 T[5].st[10].pitch = -2;       T[5].st[13].pitch = 3;
    T[5].s.drive = 0.4f;                   T[5].s.idx_dec = 0.06f;       T[5].s.level = 0.55f;
    T[6].s = PAD_FM();                     pat(&T[6], 16, 0.5f, "x.x.x.x.x.x.x.x.");
    {
        static const float ARP[8] = {0, 7, 10, 14, 3, 7, 10, 15};
        for (i = 0; i < 8; i++)
            T[6].st[2 * i].pitch = ARP[i];
    }
    T[6].s.amp_d = 0.6f;                   T[6].s.rev = 0.35f;           T[6].s.dly = 0.25f; T[6].s.level = 0.45f;
    T[7].s = MTL_FM();                     pat(&T[7], 12, 4.0f / 3.0f, ".x..x..x..x.");
    T[7].s.pan = 0.5f;                     T[7].rnd_pitch = 3;
    fp = bus(1.0f / 8.0f, 0.4f, 3500, 0.9f, 0.8f, 2.2f, 5000);
    snprintf(path, sizeof path, "%s/loop_drill.wav", dir);
    render(path, 16.0f, &fp);
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    tour(dir);
    loop_mech(dir);
    loop_drill(dir);
    return 0;
}
