/* SPDX-License-Identifier: GPL-3.0-only
 * SHARD's standalone renderer: plays the engine on the host (no hardware) and writes WAV files.
 *   cc -O2 -I build/fe -o build/shard_render tools/shard/render.c && build/shard_render OUTDIR */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define NVOICE 8
#define NPART 4
#include "fe_tables.h"
#include "../../firmware/engines/src/felucca_engine.h"
enum { P_ATK, P_REL, P_FTYPE, P_E0, P_E1, P_E2, P_E3, P_E4, P_E5, P_E6, P_E7, P_COUNT };
typedef struct track { int16_t p[P_COUNT]; voice_t v[NVOICE]; } track_t;
static track_t trk[NPART];
#include "../../firmware/engines/src/dsp.c"
#include "../../firmware/src/eng_shard.c"

static uint32_t vage;
static void hit(track_t *t, uint32_t note, uint32_t vel)
{
    uint32_t k, best = 0;
    for (k = 0; k < NVOICE; k++) if (!t->v[k].active) { best = k; break; }
    voice_t *v = &t->v[best];
    memset(v, 0, sizeof *v);
    v->note = (uint8_t)note; v->vel = (uint8_t)vel; v->gate = 1; v->active = 1; v->stage = 1;
    v->age = ++vage; v->pitch16 = v->pitch_cur = (int32_t)note * 16;
    ENG_SHARD.note_on(t, v);
}
/* one block of a track into a stereo-less mix */
static void block(track_t *t, int32_t *mix)
{
    int32_t out[CTL]; uint32_t k, i;
    memset(out, 0, sizeof out);
    for (k = 0; k < NVOICE; k++) {
        voice_t *v = &t->v[k]; vmod_t m;
        if (!v->active) continue;
        int32_t a = ENG_SHARD.amp(t, v, 0);
        if (!v->active) continue;
        a = a * v->vel / 127;
        memset(&m, 0, sizeof m);
        m.pitch16 = v->pitch16; m.inc = pitch_inc((uint32_t)clamp(v->pitch16, 0, 2047));
        m.amp0 = v->env_out; m.amp1 = a; v->env_out = a;
        ENG_SHARD.render(t, v, out, CTL, &m);
    }
    for (i = 0; i < CTL; i++) mix[i] += out[i];
}
static void wav(const char *path, const int16_t *s, uint32_t n)
{
    FILE *f = fopen(path, "wb"); uint32_t b = n * 2, x; uint16_t h;
    fwrite("RIFF", 1, 4, f); x = 36 + b; fwrite(&x, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
    x = 16; fwrite(&x, 4, 1, f); h = 1; fwrite(&h, 2, 1, f); fwrite(&h, 2, 1, f);
    x = FS; fwrite(&x, 4, 1, f); x = FS * 2; fwrite(&x, 4, 1, f); h = 2; fwrite(&h, 2, 1, f); h = 16; fwrite(&h, 2, 1, f);
    fwrite("data", 1, 4, f); fwrite(&b, 4, 1, f); fwrite(s, 2, n, f); fclose(f);
}
static void set(track_t *t, const preset_t *pr) { for (int k = 0; k < 8; k++) t->p[P_E0 + k] = pr->e[k]; }

#define MAXS (FS * 40)
static int16_t buf[MAXS];
static uint32_t xr = 12345;
static uint32_t rnd(void) { xr ^= xr << 13; xr ^= xr >> 17; xr ^= xr << 5; return xr; }
static int euclid(int k, int n, int i) { return ((i * k) % n) < k; }   /* Bjorklund-equivalent rotation */

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : ".";
    char path[512]; uint32_t n = 0, b, i;
    int32_t mix[CTL];
    /* 1: every preset, four hits each at two pitches */
    for (uint32_t pr = 0; pr < NELEM(SHARD_PRESETS); pr++) {
        memset(trk, 0, sizeof trk); set(&trk[0], &SHARD_PRESETS[pr]); n = 0;
        for (b = 0; b < (uint32_t)(FS * 4 / CTL); b++) {
            uint32_t pos = b % (FS / 2 / CTL);
            if (pos == 0) hit(&trk[0], (b / (FS / 2 / CTL)) & 2 ? 48 : 36, 120);
            memset(mix, 0, sizeof mix); block(&trk[0], mix);
            for (i = 0; i < CTL; i++) buf[n++] = (int16_t)clamp(mix[i], -32767, 32767);
        }
        snprintf(path, sizeof path, "%s/%02u_%s.wav", dir, pr + 1, SHARD_PRESETS[pr].name);
        wav(path, buf, n);
    }
    /* 2: a polymetric IDM sketch: 4 tracks, Euclidean lengths 16/13/11/7, p-locked randomness, ratchets */
    {
        static const struct { int pr, k, len, note; } TR[4] = {{7, 5, 16, 36}, {5, 3, 13, 50}, {0, 7, 11, 60}, {4, 4, 7, 72}};
        uint32_t step_s = FS * 60 / 136 / 4, steps = 128, s;   /* 136 BPM 16ths */
        memset(trk, 0, sizeof trk); n = 0;
        for (int k = 0; k < 4; k++) set(&trk[k], &SHARD_PRESETS[TR[k].pr]);
        for (s = 0; s < steps; s++) {
            uint32_t blocks = step_s / CTL, rat[4] = {0};
            for (int k = 0; k < 4; k++) {
                int st = s % TR[k].len;
                if (euclid(TR[k].k, TR[k].len, st) && (rnd() & 127) < 112) {
                    track_t *t = &trk[k];
                    set(t, &SHARD_PRESETS[TR[k].pr]);
                    if (k == 2) { t->p[P_E5] = rnd() & 127; t->p[P_E4] = 60 + (rnd() & 63); }   /* p-locked metal */
                    if (k == 3 && (s & 31) > 23) t->p[P_E6] = 90;                               /* crush the tail */
                    if (k == 1 && (rnd() & 7) == 0) rat[k] = 3;                                 /* ratchet */
                    hit(t, TR[k].note + (k == 2 ? (int)(rnd() % 7) * 2 : 0), 90 + (rnd() & 31));
                }
            }
            for (b = 0; b < blocks; b++) {
                memset(mix, 0, sizeof mix);
                for (int k = 0; k < 4; k++) {
                    if (rat[k] && b && b % (blocks / 4) == 0 && b / (blocks / 4) <= rat[k]) hit(&trk[k], TR[k].note, 80);
                    block(&trk[k], mix);
                }
                for (i = 0; i < CTL; i++) buf[n++] = (int16_t)clamp(mix[i] / 3, -32767, 32767);
            }
        }
        snprintf(path, sizeof path, "%s/00_polymetric_sketch.wav", dir);
        wav(path, buf, n);
    }
    return 0;
}
