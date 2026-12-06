/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* PULSE's sound bank: eight engines, and 64 sounds made from them in eight families of eight.
 *
 * An engine is a way of making a sound (FM, a falling sine, noise, a filter sweep, a wavefolder, a digital tone, struck
 * modes, a glitching oscillator) with four knobs. A sound is an engine, a note, the four knobs' starting values, and
 * four hidden values that only a preset sets (0 is the engine's plain voice): they are what make a CLAP and a SHAKER
 * from the same noise engine. The knobs are the track's to turn; the hidden values come with the sound.
 *
 * A family is a group of sounds by timbre (KICKS & THUDS, CLAPS & HATS ...), and each family has one form, the shape
 * its sounds draw in the track's colour. PRESET scrolls the sounds in order, family by family. */
#include "dsp.h"

enum { I_METAL, I_KICKS, I_NOISE, I_LASER, I_FOLD, I_PING, I_MODAL, I_GLITCH, NINST };
static volatile uint32_t inst_hits;      /* every hit of every engine: the screens see new ones */
static volatile float inst_level[NINST]; /* each engine's summed envelope now, for the screens */

#include "inst_metal.c"
#include "inst_kicks.c"
#include "inst_noise.c"
#include "inst_laser.c"
#include "inst_fold.c"
#include "inst_ping.c"
#include "inst_modal.c"
#include "inst_glitch.c"

/* ------------------------------------------------------------------ engines --- */
typedef void (*hit_fn)(int32_t note, float vel, const float *p, const float *h);
typedef struct {
    const char *name;
    const char *knob[4];
    hit_fn hit;
} engine_t;

enum { E_FM, E_SUB, E_NOISE, E_SWEEP, E_FOLD, E_PING, E_MODAL, E_GLITCH, NENGINE };
static const engine_t ENGINE[NENGINE] = {
    {"FM", {"RATIO", "INDEX", "BEND", "DECAY"}, metal_hit},
    {"SUB", {"DROP", "SPEED", "CLICK", "DRIVE"}, kicks_hit},
    {"NOISE", {"BURSTS", "SPACE", "RESO", "TAIL"}, noise_hit},
    {"SWEEP", {"DIVE", "SPEED", "RESO", "DECAY"}, laser_hit},
    {"FOLD", {"FOLD", "DROP", "SPEED", "DECAY"}, fold_hit},
    {"PING", {"GLIDE", "SHAPE", "CRUSH", "DECAY"}, ping_hit},
    {"MODAL", {"MATTER", "TONE", "DECAY", "STRIKE"}, modal_hit},
    {"GLITCH", {"RATE", "RANGE", "CRUSH", "DECAY"}, glitch_hit},
};

static void bank_render(float *l, float *r, uint32_t n)   /* audio interrupt: every engine's voices */
{
    metal_render(l, r, n);
    kicks_render(l, r, n);
    noise_render(l, r, n);
    laser_render(l, r, n);
    fold_render(l, r, n);
    ping_render(l, r, n);
    modal_render(l, r, n);
    glitch_render(l, r, n);
}

static void bank_panic(void)
{
    uint32_t i;
    for (i = 0; i < METAL_VOICES; i++)
        metal_v[i].on = 0;
    for (i = 0; i < KICKS_VOICES; i++)
        kicks_v[i].on = 0;
    for (i = 0; i < NOISE_VOICES; i++)
        noise_v[i].on = 0;
    for (i = 0; i < LASER_VOICES; i++)
        laser_v[i].on = 0;
    for (i = 0; i < FOLD_VOICES; i++)
        fold_v[i].on = 0;
    for (i = 0; i < PING_VOICES; i++)
        ping_v[i].on = 0;
    for (i = 0; i < MODAL_VOICES; i++)
        modal_v[i].on = 0;
    for (i = 0; i < GLITCH_VOICES; i++)
        glitch_v[i].on = 0;
}

/* --------------------------------------------------------------- the forms --- */
/* The four forms the first engines brought (pressure, static, plates, a beam) and four more. Each takes the track's
 * knobs p[4] (0..1), the hit's pulse (1 at a hit, falling), the ink and an echo colour. */

/* PINGS: bubbles. Circles rising from the bottom, the biggest lowest: p0 how many, p1 how round (a ring or a disc),
 * p3 how high they climb. A hit swells them. */
static void form_bubbles(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo)
{
    int32_t n = 3 + (int32_t)(p[0] * 4.99f), i;
    float climb = 0.5f + 0.9f * p[3];
    for (i = 0; i < n; i++) {
        float f = (float)i / (float)(n - 1), sz = r * (0.30f - 0.20f * f) * (1.0f + 0.35f * pulse);
        int32_t x = cx + (int32_t)(r * 0.45f * fm_sin_turns(f * 1.3f + 0.1f)), y = cy + (int32_t)(r * (0.62f - climb * 1.1f * f));
        if (p[1] > 0.5f && i == 0)
            ui_disc(x, y, (int32_t)sz, ink);
        else
            ui_circle(x, y, (int32_t)sz, i == 0 ? ink : (i & 1 ? ink : echo));
        if (sz > 5.0f)
            ui_circle(x, y, (int32_t)sz - 2, i == 0 ? ink : echo);
    }
}

/* TICKS: a comb of strings. Vertical lines in a row, their lengths in the mode ratios' fall: p0 how many and how
 * spread, p1 how bright (the tops), p2 how long they ring (their length). The one struck shakes. */
static void form_comb(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo)
{
    int32_t n = 4 + (int32_t)(p[0] * 4.99f), i;
    float w = r * 1.5f, len = r * (0.5f + 0.9f * p[2]);
    cv_rect(cx - (int32_t)(w * 0.5f) - 2, cy + (int32_t)(r * 0.62f), (int32_t)w + 4, 2, ink);   /* the bridge */
    for (i = 0; i < n; i++) {
        int32_t x = cx - (int32_t)(w * 0.5f) + (int32_t)(w * (float)i / (float)(n - 1));
        float l = len * (1.0f - 0.55f * (float)i / (float)n);
        int32_t top = cy + (int32_t)(r * 0.62f - l), shake = (i == n / 2 && pulse > 0.2f) ? (int32_t)(pulse * 3.0f) : 0;
        cv_line(x, cy + (int32_t)(r * 0.62f), x + shake, top, i == n / 2 ? ink : echo);
        cv_line(x + 1, cy + (int32_t)(r * 0.62f), x + 1 + shake, top, ink);
        if (p[1] > 0.3f)
            cv_rect(x - 1, top - 2, 4, 2, ink);
    }
}

/* GLITCH: broken blocks. A grid with cells knocked out of line: p0 how fine the grid, p1 how far cells are thrown,
 * p2 how many are missing. While it sounds the break moves. */
static void form_blocks(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo)
{
    int32_t n = 3 + (int32_t)(p[0] * 3.99f), i, j, cell = (int32_t)(r * 1.3f) / n;
    uint32_t seed = pulse > 0.05f ? plat_ms() / 60u : 3u;
    int32_t x0 = cx - cell * n / 2, y0 = cy - cell * n / 2;
    for (j = 0; j < n; j++)
        for (i = 0; i < n; i++) {
            uint32_t hs = ((uint32_t)(i + 1) * 2654435761u) ^ ((uint32_t)(j + 7) * 40503u) ^ (seed * 2246822519u);
            int32_t dx = 0, s = cell - 2;
            if ((hs & 255u) < (uint32_t)(p[2] * 110.0f))
                continue;                                     /* a missing cell */
            if (((hs >> 8) & 255u) < 70u)
                dx = (int32_t)(((hs >> 16) & 7u) - 3u) * (int32_t)(p[1] * (float)cell * 0.5f);
            if ((hs >> 24) & 1u)
                cv_rect(x0 + i * cell + dx, y0 + j * cell, s, s, ink);
            else {
                cv_rect(x0 + i * cell + dx, y0 + j * cell, s, 1, echo);
                cv_rect(x0 + i * cell + dx, y0 + j * cell + s - 1, s, 1, ink);
            }
        }
}

/* TONES: a wave. A sine across the frame: p0 how many cycles, p1 a harmonic riding it, p3 how tall. A hit makes it
 * ring wider. */
static void form_wave(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo)
{
    int32_t x, w = (int32_t)(r * 1.6f), px = 0, py = 0;
    float cyc = 1.0f + p[0] * 2.5f, amp = r * (0.25f + 0.35f * p[3]) * (1.0f + 0.3f * pulse);
    cv_rect(cx - w / 2, cy, w, 1, echo);
    for (x = 0; x <= w; x += 2) {
        float u = (float)x / (float)w, env = fm_sin_turns(u * 0.5f);
        int32_t y = cy - (int32_t)(amp * env * (fm_sin_turns(u * cyc) + 0.35f * p[1] * fm_sin_turns(u * cyc * 3.0f)));
        if (x) {
            cv_line(cx - w / 2 + px, py, cx - w / 2 + x, y, ink);
            cv_line(cx - w / 2 + px, py + 1, cx - w / 2 + x, y + 1, ink);
        }
        px = x;
        py = y;
    }
}

/* ---------------------------------------------------------------- families --- */
typedef void (*form_fn)(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo);
typedef struct {
    const char *name, *tag;              /* the family's name, and five letters for tight places */
    form_fn form;
} family_t;
#define NFAMILY 8
#define FAMSIZE 8
static const family_t FAMILY[NFAMILY] = {
    {"KICKS & THUDS", "KICKS", kicks_glyph},
    {"CLAPS & HATS", "CLAPS", noise_glyph},
    {"METALS & BELLS", "METAL", metal_glyph},
    {"ZAPS & LASERS", "ZAPS", laser_glyph},
    {"PINGS & BLOOPS", "PINGS", form_bubbles},
    {"TICKS & STRINGS", "TICKS", form_comb},
    {"GLITCH & TEXTURE", "GLTCH", form_blocks},
    {"TONES", "TONES", form_wave},
};

/* ------------------------------------------------------------------ sounds --- */
typedef struct {
    const char *name;
    uint8_t engine, note;
    uint8_t knob[4];                     /* 0..127: where the track's knobs start */
    uint8_t hide[4];                     /* 0..127: the hidden values (0: the engine's plain voice) */
} sound_t;
#define NSOUND (NFAMILY * FAMSIZE)
/* MODAL's MATTER: MEMBRANE 12, BAR 38, STRING 64, BELL 90, GLASS 115 */
static const sound_t SOUND[NSOUND] = {
    /* KICKS & THUDS */
    {"SUB808", E_SUB, 33, {50, 40, 10, 10}, {90, 0, 0, 0}},
    {"TIGHT", E_SUB, 38, {70, 90, 50, 40}, {0, 0, 0, 40}},
    {"THUD", E_SUB, 40, {30, 60, 0, 30}, {0, 90, 0, 30}},
    {"BOOM", E_SUB, 31, {90, 20, 20, 60}, {100, 0, 30, 0}},
    {"DRY", E_SUB, 36, {60, 110, 80, 20}, {0, 0, 0, 90}},
    {"TOM LO", E_SUB, 43, {25, 30, 20, 10}, {20, 20, 40, 0}},
    {"TOM HI", E_SUB, 52, {25, 40, 20, 10}, {0, 20, 40, 20}},
    {"DIRT", E_SUB, 36, {80, 70, 60, 127}, {0, 60, 60, 0}},
    /* CLAPS & HATS */
    {"CLAP", E_NOISE, 62, {110, 45, 55, 40}, {20, 15, 40, 0}},
    {"SNAP", E_NOISE, 70, {50, 10, 40, 20}, {40, 40, 20, 0}},
    {"HAT CL", E_NOISE, 96, {0, 0, 20, 8}, {60, 110, 30, 0}},
    {"HAT OP", E_NOISE, 96, {0, 0, 25, 55}, {60, 110, 50, 0}},
    {"SHAKER", E_NOISE, 90, {80, 80, 10, 15}, {40, 90, 60, 60}},
    {"METHAT", E_FM, 100, {110, 127, 60, 20}, {0, 80, 0, 60}},
    {"CLICK", E_NOISE, 100, {0, 0, 90, 0}, {0, 0, 0, 0}},
    {"RIM", E_MODAL, 76, {38, 100, 20, 0}, {0, 60, 0, 0}},
    /* METALS & BELLS */
    {"PLATE", E_FM, 62, {92, 70, 20, 52}, {0, 0, 0, 0}},
    {"GLASS", E_FM, 79, {116, 40, 70, 60}, {0, 0, 30, 0}},
    {"GONG", E_FM, 45, {40, 60, 50, 110}, {60, 30, 60, 30}},
    {"CLANK", E_FM, 58, {75, 110, 90, 30}, {0, 90, 0, 80}},
    {"BELL", E_MODAL, 72, {90, 70, 100, 0}, {0, 30, 0, 60}},
    {"RINGHIT", E_FM, 67, {60, 80, 10, 70}, {0, 0, 90, 0}},
    {"COWBEL", E_FM, 73, {20, 50, 68, 35}, {0, 0, 60, 0}},
    {"ANVIL", E_MODAL, 64, {38, 110, 85, 30}, {40, 0, 0, 30}},
    /* ZAPS & LASERS */
    {"LASER", E_SWEEP, 70, {80, 70, 70, 30}, {0, 0, 0, 0}},
    {"CHIRP", E_SWEEP, 84, {50, 110, 60, 15}, {0, 60, 0, 0}},
    {"RISE", E_SWEEP, 60, {60, 40, 70, 45}, {0, 0, 127, 0}},
    {"PEW", E_SWEEP, 76, {100, 90, 85, 35}, {60, 0, 0, 0}},
    {"ZAP", E_FOLD, 60, {90, 90, 100, 25}, {0, 0, 0, 30}},
    {"FOLDER", E_FOLD, 48, {110, 40, 40, 55}, {0, 50, 80, 0}},
    {"BUZZ", E_FOLD, 45, {80, 20, 20, 40}, {0, 80, 40, 90}},
    {"AIRZAP", E_SWEEP, 80, {90, 80, 40, 30}, {0, 80, 0, 110}},
    /* PINGS & BLOOPS */
    {"PING", E_PING, 84, {0, 0, 0, 55}, {0, 0, 0, 0}},
    {"BLOOP", E_PING, 60, {60, 20, 0, 40}, {127, 40, 0, 0}},
    {"BLIP", E_PING, 91, {20, 60, 0, 15}, {0, 0, 0, 0}},
    {"BEEP", E_PING, 81, {0, 100, 0, 30}, {0, 0, 30, 0}},
    {"DROP", E_PING, 72, {100, 10, 0, 50}, {0, 60, 0, 0}},
    {"BUBBLE", E_PING, 70, {80, 0, 0, 30}, {127, 0, 0, 100}},
    {"BITPNG", E_PING, 79, {10, 40, 100, 50}, {0, 0, 40, 0}},
    {"CHIME", E_MODAL, 88, {127, 90, 95, 0}, {0, 40, 0, 90}},
    /* TICKS & STRINGS */
    {"TICK", E_MODAL, 96, {38, 100, 0, 0}, {0, 0, 0, 0}},
    {"WOOD", E_MODAL, 70, {38, 60, 25, 20}, {0, 80, 0, 0}},
    {"GLASSTK", E_MODAL, 100, {120, 90, 15, 0}, {0, 0, 0, 60}},
    {"PLUCK", E_MODAL, 64, {64, 90, 55, 40}, {0, 30, 0, 40}},
    {"KOTO", E_MODAL, 67, {64, 100, 70, 15}, {20, 10, 30, 40}},
    {"MARIMB", E_MODAL, 60, {38, 50, 60, 10}, {0, 60, 0, 20}},
    {"KALIMB", E_MODAL, 74, {38, 70, 70, 0}, {60, 40, 0, 30}},
    {"METTCK", E_FM, 90, {127, 100, 30, 0}, {0, 100, 0, 0}},
    /* GLITCH & TEXTURE */
    {"GLITCH", E_GLITCH, 72, {90, 80, 40, 40}, {0, 0, 40, 0}},
    {"BITROT", E_GLITCH, 60, {60, 50, 110, 50}, {0, 20, 20, 0}},
    {"STUTTR", E_GLITCH, 76, {50, 40, 30, 70}, {100, 0, 30, 0}},
    {"GRAIN", E_NOISE, 84, {127, 127, 90, 10}, {60, 0, 100, 0}},
    {"DATA", E_GLITCH, 84, {120, 100, 60, 30}, {0, 0, 80, 60}},
    {"CRACKL", E_NOISE, 100, {80, 100, 0, 20}, {100, 127, 127, 0}},
    {"AIR", E_NOISE, 84, {0, 0, 0, 70}, {40, 60, 100, 0}},
    {"ERROR", E_GLITCH, 66, {30, 127, 127, 25}, {60, 40, 100, 0}},
    /* TONES */
    {"FMTOM", E_FM, 50, {12, 40, 10, 50}, {120, 0, 0, 0}},
    {"TABLA", E_MODAL, 62, {12, 80, 55, 0}, {0, 40, 90, 20}},
    {"SUBTN", E_SUB, 40, {15, 20, 0, 0}, {80, 0, 40, 0}},
    {"KEYS", E_FM, 72, {12, 30, 0, 60}, {0, 0, 0, 0}},
    {"HARMNC", E_PING, 76, {0, 20, 0, 60}, {0, 0, 127, 40}},
    {"STEEL", E_MODAL, 69, {90, 80, 80, 0}, {0, 20, 0, 40}},
    {"TAPZ", E_PING, 67, {40, 30, 30, 20}, {0, 0, 60, 0}},
    {"BOWL", E_MODAL, 57, {90, 40, 120, 0}, {30, 0, 0, 60}},
};

/* a sound named, its index (NSOUND if none): the defaults use names, so the table can be reordered */
static uint32_t bank_find(const char *name)
{
    uint32_t i, k;
    for (i = 0; i < NSOUND; i++) {
        for (k = 0; name[k] && name[k] == SOUND[i].name[k]; k++)
            ;
        if (!name[k] && !SOUND[i].name[k])
            return i;
    }
    return NSOUND;
}

static const engine_t *bank_engine(uint32_t s) { return &ENGINE[SOUND[s % NSOUND].engine]; }
static const family_t *bank_family(uint32_t s) { return &FAMILY[(s % NSOUND) / FAMSIZE]; }

/* sound s plays: the note, velocity 0..1, the knobs (0..127, the track's own or the sound's), its hidden values */
static void bank_hit(uint32_t s, int32_t note, float vel, const uint8_t *knob)
{
    const sound_t *d = &SOUND[s % NSOUND];
    float p[4], h[4];
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        p[i] = (float)knob[i] / 127.0f;
        h[i] = (float)d->hide[i] / 127.0f;
    }
    ENGINE[d->engine].hit(note, vel, p, h);
}
