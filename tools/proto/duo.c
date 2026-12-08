/* IDMachine PULSE: DUO, one song through two palettes (a prototype tool, not the firmware).
 *
 * The same sequencer, mix, FX and master either way; only the sounds differ: the new engines (FM DRUM, NOISE, as in
 * FM LAB) or the 0.17 bank (bank.c as the firmware has it: its 64 sounds, their knobs, a note). Each track: a voice
 * source into its own bus, then PULSE's chain as it matters here (an AMP decay retriggered by each hit, the level,
 * an equal-power pan, the delay and reverb sends), the firmware's FX bus, the 0.18 master.
 *
 *   duo serve                 stdin "F <params>" or "B s note k1 k2 k3 k4 decay": a 0.16 s hit, float32 mono, stdout
 *   duo song in.txt out.wav   a song: its tracks, their sounds, its hits at exact samples (tools/proto/songs.py)
 *
 * Copyright (C) 2026 Mike Podolak. MIT. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fastmath.h"
#define RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
static int32_t cv_y0, cv_y1, cv_oy;
#define cv_begin(...) ((void)0)
#define cv_blit(...) ((void)0)
static void cv_pset(int32_t x, int32_t y, uint16_t c) { (void)x; (void)y; (void)c; }
static void cv_rect(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
static void cv_line(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint16_t c) { (void)x0; (void)y0; (void)x1; (void)y1; (void)c; }
static inline int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
#include "ui.c"
#include "bank.c"
#define PLAT_POOL
#define APP_BLOCK 32
#include "fxbus.c"

/* ------------------------------------------------------------------------------- the new engines --- */
enum { NZ_WHITE, NZ_LFSR, NZ_METAL, NZ_CRACKLE };
typedef struct {
    int eng;                             /* 0 FM DRUM, 1 NOISE, 2 the bank */
    float note, ratio, detune, index, idx_dec, idx_sus, fb, sweep, sweep_t, amp_a, amp_h, amp_d;
    float noise, noise_d, noise_f, noise_q, click, drive;
    int parallel, noise_hp, ntype;
    float pitch, freq, q, fsweep, fsweep_t, nhp;
    int bs, bnote, bk[4];                /* the bank: its sound, note, knobs */
} snd_t;

typedef struct {
    int on;
    snd_t s;
    float t, pc, pm, prev, vel;
    uint32_t rng, lfsr;
    float mph[6], held, crk;
    svf_t nf, nf2;
} voice_t;

static float lfsr_step(voice_t *v)
{
    uint32_t b = ((v->lfsr >> 0) ^ (v->lfsr >> 1)) & 1u;
    v->lfsr = (v->lfsr >> 1) | (b << 6);
    return (v->lfsr & 1u) ? 1.0f : -1.0f;
}

static void voice_render(voice_t *v, float *out, int n)   /* mono, added into out */
{
    const snd_t *s = &v->s;
    int i;
    for (i = 0; i < n && v->on; i++) {
        float t = v->t, a, x = 0.0f;
        a = t < s->amp_a ? t / (s->amp_a > 1e-5f ? s->amp_a : 1e-5f)
          : t < s->amp_a + s->amp_h ? 1.0f : expf(-(t - s->amp_a - s->amp_h) * 6.9f / s->amp_d);
        if (s->eng == 0) {
            float semis = s->sweep * expf(-t / (s->sweep_t > 1e-4f ? s->sweep_t : 1e-4f));
            float fc = dsp_note_f(s->note + semis), fmod = fc * s->ratio * (1.0f + s->detune * 0.01f);
            float idx = s->index * (s->idx_sus + (1.0f - s->idx_sus) * expf(-t / (s->idx_dec > 1e-4f ? s->idx_dec : 1e-4f)));
            float m = dsp_sin(v->pm + s->fb * v->prev * 0.16f), c;
            v->prev = m;
            c = s->parallel ? 0.6f * dsp_sin(v->pc) + 0.15f * idx * m : dsp_sin(v->pc + idx * m * 0.16f);
            v->pc += fc / SR;
            v->pm += fmod / SR;
            v->pc -= (float)(int)v->pc;
            v->pm -= (float)(int)v->pm;
            x = c * a;
            if (s->noise > 0.0f) {
                float nz = dsp_noise(&v->rng), ne = expf(-t / s->noise_d);
                svf_out_t o = svf_run(&v->nf, nz, svf_g(s->noise_f), 1.0f / s->noise_q);
                x += (s->noise_hp ? o.hp : o.bp * 1.6f) * s->noise * ne;
            }
            if (s->click > 0.0f)
                x += dsp_noise(&v->rng) * s->click * expf(-t / 0.0012f);
        } else {
            float src = 0.0f, f;
            float fs = s->freq * exp2f(s->fsweep * expf(-t / (s->fsweep_t > 1e-4f ? s->fsweep_t : 1e-4f)) / 12.0f);
            svf_out_t o;
            if (s->ntype == NZ_WHITE)
                src = dsp_noise(&v->rng);
            else if (s->ntype == NZ_LFSR) {
                f = dsp_note_f(s->pitch) * 8.0f / SR;
                v->crk += f;
                while (v->crk >= 1.0f) {
                    v->crk -= 1.0f;
                    v->held = lfsr_step(v);
                }
                src = v->held;
            } else if (s->ntype == NZ_METAL) {
                static const float R[6] = {1.0f, 1.4471f, 1.6170f, 1.9265f, 2.5028f, 2.6637f};
                int k;
                for (k = 0; k < 6; k++) {
                    v->mph[k] += dsp_note_f(s->pitch) * R[k] / SR;
                    v->mph[k] -= (float)(int)v->mph[k];
                    src += v->mph[k] < 0.5f ? 0.3f : -0.3f;
                }
            } else {
                if ((dsp_noise(&v->rng) + 1.0f) * 0.5f < dsp_note_f(s->pitch) / SR * 4.0f)
                    v->held = dsp_noise(&v->rng) > 0.0f ? 1.0f : -1.0f;
                else
                    v->held *= 0.6f;
                src = v->held;
            }
            o = svf_run(&v->nf, src, svf_g(fs), 1.0f / s->q);
            x = (s->nhp > 0.5f ? o.hp : o.bp * 1.5f) * a;
            if (s->nhp > 0.5f) {
                svf_out_t o2 = svf_run(&v->nf2, x, svf_g(fs * 0.7f), 1.2f);
                x = o2.hp;
            }
        }
        if (s->drive > 0.0f)
            x = tanhf(x * (1.0f + s->drive * 5.0f)) / (1.0f + s->drive * 1.5f);
        out[i] += x * v->vel;
        v->t += 1.0f / SR;
        if (t > s->amp_a + s->amp_h + s->amp_d * 1.6f && (s->eng != 0 || s->noise == 0.0f || t > s->noise_d * 8))
            v->on = 0;
    }
}

/* "F k=v k=v ...": a new-engine sound from its defaults */
static void parse_new(snd_t *s, char *p)
{
    char *tok;
    memset(s, 0, sizeof *s);
    s->ratio = 1;
    s->index = 1;
    s->idx_dec = 0.05f;
    s->sweep_t = 0.03f;
    s->amp_d = 0.3f;
    s->noise_d = 0.05f;
    s->noise_f = 3000;
    s->noise_q = 1;
    s->note = 36;
    s->pitch = 60;
    s->freq = 8000;
    s->q = 0.7f;
    s->fsweep_t = 0.05f;
    for (tok = strtok(p, " \t\n"); tok; tok = strtok(0, " \t\n")) {
        char *eq = strchr(tok, '=');
        float v;
        if (!eq)
            continue;
        *eq = 0;
        v = (float)atof(eq + 1);
#define K(name) if (!strcmp(tok, #name)) s->name = v; else
        K(eng) K(note) K(ratio) K(detune) K(index) K(idx_dec) K(idx_sus) K(fb) K(sweep) K(sweep_t) K(amp_a) K(amp_h)
        K(amp_d) K(noise) K(noise_d) K(noise_f) K(noise_q) K(click) K(drive) K(parallel) K(noise_hp) K(ntype)
        K(pitch) K(freq) K(q) K(fsweep) K(fsweep_t) K(nhp) {}
#undef K
    }
}

/* ------------------------------------------------------------------------------- serve: one hit --- */
#define HN 7056
static void serve(void)
{
    static float out[HN], L[HN], R[HN];
    char line[2048];
    int b;
    while (fgets(line, sizeof line, stdin)) {
        memset(out, 0, sizeof out);
        if (line[0] == 'F') {
            voice_t v;
            memset(&v, 0, sizeof v);
            parse_new(&v.s, line + 1);
            v.on = 1;
            v.vel = 1;
            v.rng = 12345u;
            v.lfsr = 0x5Bu;
            voice_render(&v, out, HN);
        } else if (line[0] == 'B') {
            int s, note, k[4], i;
            float dec;
            uint8_t kn[4];
            sscanf(line + 1, "%d %d %d %d %d %d %f", &s, &note, &k[0], &k[1], &k[2], &k[3], &dec);
            for (i = 0; i < 4; i++)
                kn[i] = (uint8_t)k[i];
            bank_panic();
            memset(L, 0, sizeof L);
            memset(R, 0, sizeof R);
            bank_hit(0, (uint32_t)s, note, 1.0f, kn);
            for (i = 0; i < HN; i += 32) {
                for (b = 0; b < DSP_NBUS; b++) {
                    bus_l[b] = L + i;
                    bus_r[b] = R + i;
                }
                bank_render(L + i, R + i, 32);
            }
            for (i = 0; i < HN; i++)
                out[i] = (L[i] + R[i]) * 0.5f * (dec > 0.0f ? expf(-(float)i / SR * 6.9f / dec) : 1.0f);
        }
        fwrite(out, 4, HN, stdout);
        fflush(stdout);
    }
}

/* ------------------------------------------------------------------------------- song --- */
#define NT 8
#define NV 2                             /* two voices a track, as PULSE */
typedef struct {
    snd_t s;
    float level, pan, dly, rev, envd;    /* envd: PULSE's AMP decay (s, 0 off), retriggered by each hit */
    voice_t v[NV];
    int nv;
    float envt;
    float bl[APP_BLOCK], br[APP_BLOCK];
} trk_t;
typedef struct {
    uint32_t at;
    int t;
    float pitch, vel;
    char lock[256];
} ev_t;

static trk_t T[NT];
static ev_t *E;
static int NE;

static void fire(const ev_t *e)
{
    trk_t *k = &T[e->t];
    snd_t s = k->s;
    if (e->lock[0]) {                    /* a lock: some parameters of the track's sound, this hit only */
        char buf[256];
        snd_t o = s;
        strcpy(buf, e->lock);
        if (s.eng == 2) {
            int n = sscanf(buf, "%d %d %d %d %d %d", &o.bs, &o.bnote, &o.bk[0], &o.bk[1], &o.bk[2], &o.bk[3]);
            if (n == 6)
                s = o;
        } else {
            char *tok;
            for (tok = strtok(buf, " "); tok; tok = strtok(0, " ")) {
                char *eq = strchr(tok, '=');
                float v;
                if (!eq)
                    continue;
                *eq = 0;
                v = (float)atof(eq + 1);
#define K(name) if (!strcmp(tok, #name)) o.name = v; else
                K(note) K(ratio) K(index) K(idx_dec) K(idx_sus) K(fb) K(sweep) K(amp_d) K(noise) K(noise_d) K(noise_f)
                K(click) K(drive) K(pitch) K(freq) K(q) {}
#undef K
            }
            s = o;
        }
    }
    k->envt = 0.0f;
    if (s.eng == 2) {
        uint8_t kn[4] = {(uint8_t)s.bk[0], (uint8_t)s.bk[1], (uint8_t)s.bk[2], (uint8_t)s.bk[3]};
        bank_hit((uint32_t)e->t, (uint32_t)s.bs, s.bnote + (int)lroundf(e->pitch), e->vel, kn);
    } else {
        voice_t *v = &k->v[k->nv++ % NV];
        memset(v, 0, sizeof *v);
        v->s = s;
        v->s.note += e->pitch;
        v->s.pitch += e->pitch;
        v->on = 1;
        v->vel = e->vel;
        v->rng = 0x9E3779B9u ^ e->at;
        v->lfsr = 0x5Bu;
    }
}

static void song(const char *in, const char *outp)
{
    FILE *f = fopen(in, "r");
    char line[2048];
    float bpm = 120, secs = 10, master = 0.5f;
    fx_par_t fp;
    uint32_t total, at, i;
    int16_t *out;
    float lim = 1.0f;
    double lim_sum = 0;
    long lim_n = 0;
    int ei = 0, b;
    memset(&fp, 0, sizeof fp);
    fp.fb = 0.4f;
    fp.tone = 0.3f;
    fp.spread = 0.8f;
    fp.size = 0.8f;
    fp.decay = 2.0f;
    fp.damp = 0.4f;
    E = calloc(200000, sizeof *E);
    while (fgets(line, sizeof line, f)) {
        int t;
        if (!strncmp(line, "SONG", 4))
            sscanf(line + 4, "%f %f %f", &bpm, &secs, &master);
        else if (!strncmp(line, "FX", 2)) {
            float dly_bars, tone_hz, damp_hz;
            sscanf(line + 2, "%f %f %f %f %f %f %f %f", &dly_bars, &fp.fb, &tone_hz, &fp.spread, &fp.size, &fp.decay,
                   &damp_hz, &fp.d2r);
            fp.dly_frames = dly_bars * 240.0f / bpm * FX_SR;
            while (fp.dly_frames > (float)(FX_DLY_MAX - 4u))
                fp.dly_frames *= 0.5f;
            fp.tone = 1.0f - expf(-6.2832f * tone_hz / FX_SR);
            fp.damp = 1.0f - expf(-6.2832f * damp_hz / FX_SR);
        } else if (!strncmp(line, "TRACK", 5)) {
            char *rest;
            sscanf(line + 5, "%d", &t);
            rest = strchr(line + 6, '|');
            sscanf(line + 5, "%d %f %f %f %f %f", &t, &T[t].level, &T[t].pan, &T[t].dly, &T[t].rev, &T[t].envd);
            if (rest && rest[1] == 'B') {
                memset(&T[t].s, 0, sizeof T[t].s);
                T[t].s.eng = 2;
                sscanf(rest + 2, "%d %d %d %d %d %d", &T[t].s.bs, &T[t].s.bnote, &T[t].s.bk[0], &T[t].s.bk[1],
                       &T[t].s.bk[2], &T[t].s.bk[3]);
            } else if (rest)
                parse_new(&T[t].s, rest + 2);
        } else if (line[0] == 'E') {
            ev_t *e = &E[NE++];
            char *rest;
            sscanf(line + 1, "%u %d %f %f", &e->at, &e->t, &e->pitch, &e->vel);
            rest = strchr(line, '|');
            if (rest) {
                strncpy(e->lock, rest + 1, sizeof e->lock - 1);
                e->lock[strcspn(e->lock, "\n")] = 0;
            }
        }
    }
    fclose(f);
    total = (uint32_t)(secs * SR);
    out = calloc(total * 2u, sizeof *out);
    memset(&fxb, 0, sizeof fxb);
    fxb.rsize = fp.size;
    fxb.dpos = fp.dly_frames;
    for (at = 0; at < total; at += APP_BLOCK) {
        float L[APP_BLOCK] = {0}, R[APP_BLOCK] = {0};
        int t, j, q;
        while (ei < NE && E[ei].at < at + APP_BLOCK)   /* the hits in this block (from its start: 0.7 ms at most) */
            fire(&E[ei++]);
        memset(fx_snd_d, 0, sizeof fx_snd_d);
        memset(fx_snd_r, 0, sizeof fx_snd_r);
        for (t = 0; t < NT; t++) {
            memset(T[t].bl, 0, sizeof T[t].bl);
            memset(T[t].br, 0, sizeof T[t].br);
            bus_l[t] = T[t].bl;
            bus_r[t] = T[t].br;
        }
        bank_render(L, R, APP_BLOCK);    /* (the bank's voices: into their tracks' buses) */
        for (t = 0; t < NT; t++) {
            trk_t *k = &T[t];
            float gl = cosf((k->pan + 1.0f) * 0.785398f) * 1.4142f, gr = sinf((k->pan + 1.0f) * 0.785398f) * 1.4142f;
            float mono[APP_BLOCK] = {0};
            for (q = 0; q < NV; q++)
                if (k->v[q].on)
                    voice_render(&k->v[q], mono, APP_BLOCK);
            for (j = 0; j < APP_BLOCK; j++) {
                float x = mono[j] + (k->bl[j] + k->br[j]) * 0.5f;
                if (k->envd > 0.0f)
                    x *= expf(-k->envt * 6.9f / k->envd);
                k->envt += 1.0f / SR;
                x *= k->level;
                L[j] += x * gl;
                R[j] += x * gr;
                fx_snd_d[j] += x * k->dly;
                fx_snd_r[j] += x * k->rev;
            }
        }
        fx_render(L, R, APP_BLOCK, &fp, 1);
        for (j = 0; j < APP_BLOCK && at + (uint32_t)j < total; j++) {   /* the 0.18 master */
            float l = L[j] * master * 1.25f, r = R[j] * master * 1.25f, a = fabsf(l) > fabsf(r) ? fabsf(l) : fabsf(r);
            float kk = a > 0.72f ? 0.72f / a : 1.0f, y;
            lim += (kk - lim) * (kk < lim ? 0.35f : 0.00025f);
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
    f = fopen(outp, "wb");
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
    (void)i;
    (void)b;
    printf("duo: %s, %d hits, %.1f s, the limiter at %.2f dB on average\n", outp, NE, (double)secs,
           20.0 * log10(lim_sum / (double)(lim_n ? lim_n : 1)));
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "serve"))
        serve();
    else if (argc > 3 && !strcmp(argv[1], "song"))
        song(argv[2], argv[3]);
    else
        fprintf(stderr, "duo serve | duo song in.txt out.wav\n");
    return 0;
}
