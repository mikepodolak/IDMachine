/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* PULSE's sound bank: eight engines, and 64 sounds made from them in eight families of eight.
 *
 * An engine is a way of making a sound (FM, a falling sine, noise, a filter sweep, a wavefolder, a digital tone, struck
 * modes, a glitching oscillator) with four knobs. A sound is an engine, a note, the four knobs' starting values, and
 * four hidden values that only a preset sets (0 is the engine's plain voice): they are what make a CLAP and a SHAKER
 * from the same noise engine. The knobs are the track's to turn; the hidden values come with the sound.
 *
 * A family is a group of sounds by timbre (KICKS & THUDS, CLAPS & HATS ...), and each family has one form, the one
 * shape all its sounds draw in the track's colour (core/forms.c). PRESET scrolls the sounds in order, family by family. */
#define DSP_COST_ON                      /* (0.32: the CPU monitor, dsp.h) */
#include "dsp.h"

enum { I_METAL, I_KICKS, I_NOISE, I_LASER, I_FOLD, I_PING, I_MODAL, I_GLITCH, I_FMD, I_NZV, NINST };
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
#include "inst_fmd.c"
#include "inst_nzv.c"
#include "forms.c"

/* ------------------------------------------------------------------ engines --- */
typedef void (*hit_fn)(int32_t note, float vel, const float *p, const float *h);
typedef struct {
    const char *name;
    const char *knob[4];
    hit_fn hit;
} engine_t;

/* FM DRUM and NOISE (0.19, the voice redesign's first step): sixteen parameters each, not four knobs and four hidden
 * values. Until a track carries its own sixteen (the next step), a sound's first hidden value picks a patch below and
 * the four knobs turn four of its parameters (FMD_KNOB, NZV_KNOB). */
static const uint8_t FMD_PATCH[][NFMD] = {
    {64, 14, 64, 11, 37, 0, 0, 0, 9, 45, 53, 0, 0, 82, 79, 13},     /* FMKICK */
    {64, 42, 64, 37, 42, 0, 30, 0, 0, 75, 48, 0, 0, 82, 79, 25},    /* FMPERC */
    {64, 18, 64, 22, 33, 0, 0, 0, 0, 75, 40, 0, 30, 69, 62, 53},    /* FMSNR */
    {64, 58, 64, 44, 47, 0, 85, 0, 0, 75, 36, 0, 10, 58, 97, 0},    /* FMMETL */
    {64, 22, 64, 11, 113, 64, 0, 127, 0, 75, 113, 0, 0, 82, 79, 0}, /* FMCHRD */
    {64, 14, 64, 2, 66, 0, 0, 0, 18, 75, 77, 0, 0, 82, 79, 0},      /* FMSUB */
    /* 0.22: the factory sounds, LOWS BODIES TICKS GRAINS (tools/voice_sounds.py) */
    {64, 14, 64, 6, 33, 0, 0, 0, 9, 45, 53, 0, 0, 82, 79, 6},   /* THUMP */
    {64, 30, 64, 41, 14, 0, 0, 0, 7, 23, 40, 0, 0, 82, 79, 21},   /* THWACK */
    {64, 14, 64, 0, 33, 0, 0, 0, 0, 75, 69, 0, 51, 28, 97, 0},   /* SUBTIK */
    {64, 14, 64, 5, 47, 0, 0, 0, 42, 84, 76, 0, 0, 82, 79, 0},   /* SINK */
    {64, 46, 64, 10, 70, 0, 0, 127, 21, 84, 59, 0, 0, 82, 79, 0},   /* DULL */
    {64, 14, 64, 10, 47, 0, 25, 0, 7, 39, 40, 38, 0, 82, 79, 0},   /* PULSE */
    {64, 14, 64, 2, 66, 0, 0, 0, 18, 75, 91, 0, 0, 82, 79, 0},   /* ABYSS */
    {64, 14, 64, 32, 14, 0, 51, 0, 11, 39, 49, 51, 17, 41, 34, 0},   /* GRITLO */
    {64, 42, 64, 21, 33, 0, 0, 0, 0, 75, 36, 0, 0, 82, 79, 17},   /* BLOCK */
    {64, 54, 64, 14, 66, 38, 0, 127, 0, 75, 72, 0, 0, 82, 79, 0},   /* HOLLOW */
    {64, 18, 64, 16, 55, 0, 0, 0, 14, 62, 72, 0, 0, 82, 79, 0},   /* TOM */
    {64, 34, 64, 11, 75, 0, 17, 0, 0, 75, 64, 0, 0, 82, 79, 0},   /* PIPE */
    {64, 50, 64, 29, 33, 0, 0, 0, 0, 75, 79, 0, 0, 82, 79, 0},   /* TINE */
    {64, 58, 64, 48, 55, 0, 85, 0, 0, 75, 60, 0, 8, 58, 65, 0},   /* CLONK */
    {64, 58, 64, 19, 55, 25, 0, 127, 0, 75, 87, 0, 0, 82, 79, 0},   /* PRISM */
    {64, 26, 64, 48, 47, 0, 0, 0, 25, 52, 55, 0, 0, 82, 79, 0},   /* RUBBER */
    {64, 102, 64, 32, 8, 0, 0, 0, 0, 75, 15, 0, 0, 82, 79, 0},   /* FMTIK */
    {64, 18, 64, 16, 33, 0, 0, 0, 0, 75, 36, 0, 51, 82, 73, 64},   /* CRISP */
    {64, 58, 64, 32, 14, 0, 0, 0, 0, 75, 24, 0, 17, 41, 89, 85},   /* EDGE */
    {64, 6, 64, 48, 94, 0, 85, 0, 0, 75, 82, 38, 25, 117, 24, 0},   /* VOID */
};
static const uint8_t NZV_PATCH[][16] = {
    {16, 64, 21, 91, 68, 64, 78, 26, 0, 0},                          /* NZTICK */
    {48, 64, 21, 74, 44, 64, 78, 41, 0, 0},                          /* NZGRIT */
    {16, 64, 21, 90, 64, 64, 78, 22, 0, 0},   /* PIN */
    {112, 64, 21, 75, 15, 64, 78, 70, 0, 0},   /* DUST */
    {80, 64, 21, 75, 95, 64, 78, 47, 0, 0},   /* METTIK */
    {48, 64, 21, 60, 32, 64, 78, 27, 0, 64},   /* CRACK */
    {16, 64, 21, 90, 32, 48, 83, 64, 38, 0},   /* SWISH */
    {16, 64, 21, 60, 82, 112, 33, 33, 0, 0},   /* BITTIK */
    {80, 64, 21, 93, 40, 64, 78, 41, 0, 25},   /* HATCL */
    {16, 64, 21, 66, 32, 48, 97, 70, 25, 0},   /* SMEAR */
    {80, 64, 21, 96, 32, 64, 78, 91, 0, 0},   /* HATOP */
    {16, 64, 21, 33, 95, 112, 91, 80, 0, 0},   /* RISER */
    {112, 64, 21, 86, 32, 64, 78, 85, 0, 0},   /* FIZZ */
    {48, 64, 107, 69, 64, 64, 78, 66, 0, 76},   /* GRIME */
};
static const uint8_t FMD_KNOB[4] = {FMD_RATIO, FMD_INDEX, FMD_SWEEP, FMD_DECAY};
static const uint8_t NZV_KNOB[4] = {NZV_FREQ, NZV_RESO, NZV_SWEEP, NZV_DECAY};
#define NFMD_PATCH (sizeof FMD_PATCH / sizeof FMD_PATCH[0])
#define NNZV_PATCH (sizeof NZV_PATCH / sizeof NZV_PATCH[0])

static void bank_patch(uint8_t *P, const uint8_t *base, const uint8_t *map, const float *p)
{
    uint32_t i;
    for (i = 0; i < 16u; i++)
        P[i] = base[i];
    for (i = 0; i < 4u; i++)
        P[map[i]] = (uint8_t)(p[i] * 127.0f + 0.5f);
}
static void fmd_bank_hit(int32_t note, float vel, const float *p, const float *h)
{
    uint8_t P[16];
    bank_patch(P, FMD_PATCH[(uint32_t)(h[0] * 127.0f + 0.5f) % NFMD_PATCH], FMD_KNOB, p);
    fmd_hit(note, vel, P);
}
static void nzv_bank_hit(int32_t note, float vel, const float *p, const float *h)
{
    uint8_t P[16];
    bank_patch(P, NZV_PATCH[(uint32_t)(h[0] * 127.0f + 0.5f) % NNZV_PATCH], NZV_KNOB, p);
    nzv_hit(note, vel, P);
}

enum { E_FM, E_SUB, E_NOISE, E_SWEEP, E_FOLD, E_PING, E_MODAL, E_GLITCH, E_FMD, E_NZV, NENGINE };
static const engine_t ENGINE[NENGINE] = {
    {"FM", {"RATIO", "INDEX", "BEND", "DECAY"}, metal_hit},
    {"SUB", {"DROP", "SPEED", "CLICK", "DRIVE"}, kicks_hit},
    {"NOISE", {"BURSTS", "SPACE", "RESO", "TAIL"}, noise_hit},
    {"SWEEP", {"DIVE", "SPEED", "RESO", "DECAY"}, laser_hit},
    {"FOLD", {"FOLD", "DROP", "SPEED", "DECAY"}, fold_hit},
    {"PING", {"GLIDE", "SHAPE", "CRUSH", "DECAY"}, ping_hit},
    {"MODAL", {"MATTER", "TONE", "DECAY", "STRIKE"}, modal_hit},
    {"GLITCH", {"RATE", "RANGE", "CRUSH", "DECAY"}, glitch_hit},
    {"FM DRUM", {"RATIO", "INDEX", "SWEEP", "DECAY"}, fmd_bank_hit},
    {"NOISE2", {"FREQ", "RESO", "SWEEP", "DECAY"}, nzv_bank_hit},
};

static void bank_render(float *l, float *r, uint32_t n)   /* audio interrupt: every engine's voices */
{
    static void (*const R[NENGINE])(float *, float *, uint32_t) = {metal_render, kicks_render, noise_render, laser_render,
        fold_render, ping_render, modal_render, glitch_render, fmd_render, nzv_render};
    uint32_t e;
    for (e = 0; e < NENGINE; e++) {
        dsp_cost_to(DSP_NBUS);           /* (0.32: each voice's time to its bus, the rest to none) */
        R[e](l, r, n);
    }
    dsp_cost_to(DSP_NBUS);
}

/* a track plays at most two voices: a new hit fades out (in ~10 ms) every voice on its bus older than the hit before
 * it. A drum machine's way; it caps the voices a busy pattern rings at about two a track. */
static uint32_t bus_prev[DSP_NBUS];      /* the stamp of each bus's last hit */
static volatile uint8_t bank_lean;       /* the audio near its budget: one voice a track (every older one out) */
static void bank_choke(uint32_t bus)
{
    uint32_t before = bank_lean ? dsp_stamp : bus_prev[bus];
    if (!before)
        return;
    metal_choke(bus, before);
    kicks_choke(bus, before);
    noise_choke(bus, before);
    laser_choke(bus, before);
    fold_choke(bus, before);
    ping_choke(bus, before);
    modal_choke(bus, before);
    glitch_choke(bus, before);
    fmd_choke(bus, before);
    nzv_choke(bus, before);
}

static void bank_cut(uint32_t bus)       /* (0.33) CUT: every voice on bus out (in ~10 ms), a choke from another track */
{
    uint32_t before = dsp_stamp + 1u;
    bus %= DSP_NBUS;
    metal_choke(bus, before);
    kicks_choke(bus, before);
    noise_choke(bus, before);
    laser_choke(bus, before);
    fold_choke(bus, before);
    ping_choke(bus, before);
    modal_choke(bus, before);
    glitch_choke(bus, before);
    fmd_choke(bus, before);
    nzv_choke(bus, before);
}

#ifdef PLAT_HOST
static void bank_bus_count(uint8_t *n)   /* (the simulator's CPU log) the voices sounding on each bus */
{
    uint32_t i;
#define BBC(arr, N) for (i = 0; i < N; i++) if (arr[i].on) n[arr[i].bus % DSP_NBUS]++;
    BBC(metal_v, METAL_VOICES) BBC(kicks_v, KICKS_VOICES) BBC(noise_v, NOISE_VOICES) BBC(laser_v, LASER_VOICES)
    BBC(fold_v, FOLD_VOICES) BBC(ping_v, PING_VOICES) BBC(modal_v, MODAL_VOICES) BBC(glitch_v, GLITCH_VOICES)
    BBC(fmd_v, FMD_VOICES) BBC(nzv_v, NZV_VOICES)
#undef BBC
}
#endif
static uint32_t bank_voices(void)        /* the voices sounding now, every engine's */
{
    uint32_t i, n = 0;
    for (i = 0; i < METAL_VOICES; i++)
        n += metal_v[i].on;
    for (i = 0; i < KICKS_VOICES; i++)
        n += kicks_v[i].on;
    for (i = 0; i < NOISE_VOICES; i++)
        n += noise_v[i].on;
    for (i = 0; i < LASER_VOICES; i++)
        n += laser_v[i].on;
    for (i = 0; i < FOLD_VOICES; i++)
        n += fold_v[i].on;
    for (i = 0; i < PING_VOICES; i++)
        n += ping_v[i].on;
    for (i = 0; i < MODAL_VOICES; i++)
        n += modal_v[i].on;
    for (i = 0; i < GLITCH_VOICES; i++)
        n += glitch_v[i].on;
    for (i = 0; i < FMD_VOICES; i++)
        n += fmd_v[i].on;
    for (i = 0; i < NZV_VOICES; i++)
        n += nzv_v[i].on;
    return n;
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
    for (i = 0; i < FMD_VOICES; i++)
        fmd_v[i].on = 0;
    for (i = 0; i < NZV_VOICES; i++)
        nzv_v[i].on = 0;
}

/* the forms: core/forms.c (one a family, solid and shaded in the track's colour) */

/* ---------------------------------------------------------------- families --- */
typedef void (*form_fn)(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo);
typedef struct {
    const char *name, *tag;              /* the family's name, and five letters for tight places */
    form_fn form;
    fx_ramp_t ramp;                      /* its own gradient (the EDIT page, the PRESET overlay, the splash) */
    float look[4];                       /* the form's fixed shape: every sound in the family draws the same */
} family_t;
#define NFAMILY 13
#define FAMSIZE 8
static const family_t FAMILY[NFAMILY] = {
    {"KICKS & THUDS", "KICKS", form_kick, {{RGB(255, 178, 36), RGB(255, 84, 64), RGB(204, 0, 72)}, 3}, {0.5f, 0.5f, 0.5f, 0.5f}},
    {"CLAPS & HATS", "CLAPS", form_shards, {{RGB(176, 255, 64), RGB(255, 214, 64), RGB(255, 120, 128)}, 3}, {0.6f, 0.5f, 0.4f, 0.6f}},
    {"METALS & BELLS", "METAL", form_rings, {{RGB(80, 255, 120), RGB(0, 220, 255), RGB(40, 70, 255)}, 3}, {0.5f, 0.5f, 0.6f, 0.5f}},
    {"ZAPS & LASERS", "ZAPS", form_beams, {{RGB(255, 240, 150), RGB(255, 112, 24), RGB(200, 12, 24)}, 3}, {0.6f, 0.4f, 0.6f, 0.5f}},
    {"PINGS & BLOOPS", "PINGS", form_spheres, {{RGB(40, 244, 236), RGB(124, 140, 255), RGB(255, 132, 216)}, 3}, {0.3f, 0.5f, 0.5f, 0.6f}},
    {"TICKS & STRINGS", "TICKS", form_strings, {{RGB(255, 226, 172), RGB(64, 224, 224), RGB(0, 104, 128)}, 3}, {0.3f, 0.4f, 0.5f, 0.6f}},
    {"GLITCH & TEXTURE", "GLTCH", form_cloud, {{RGB(255, 60, 70), RGB(255, 200, 40), RGB(60, 255, 160), RGB(0, 200, 255)}, 4}, {0.4f, 0.6f, 0.5f, 0.6f}},
    {"TONES", "TONES", form_wave_solid, {{RGB(50, 70, 255), RGB(140, 96, 255), RGB(214, 170, 255)}, 3}, {0.25f, 0.6f, 0.5f, 0.6f}},
    {"FM LAB", "FMLAB", form_spectrum, {{RGB(255, 255, 255), RGB(255, 60, 140), RGB(90, 0, 160)}, 3}, {0.4f, 0.6f, 0.5f, 0.5f}},
    {"LOWS", "LOWS", form_well, {{RGB(255, 210, 120), RGB(255, 96, 32), RGB(110, 20, 0)}, 3}, {0.5f, 0.4f, 0.5f, 0.5f}},
    {"BODIES", "BODY", form_blocks, {{RGB(255, 236, 200), RGB(200, 150, 90), RGB(70, 40, 20)}, 3}, {0.5f, 0.5f, 0.5f, 0.5f}},
    {"TICKS", "TICKS", form_dots, {{RGB(210, 255, 250), RGB(40, 200, 220), RGB(0, 60, 110)}, 3}, {0.5f, 0.5f, 0.5f, 0.5f}},
    {"GRAINS", "GRAIN", form_hatch, {{RGB(230, 230, 230), RGB(140, 140, 160), RGB(30, 30, 50)}, 3}, {0.5f, 0.5f, 0.5f, 0.5f}},
};

/* ------------------------------------------------------------------ sounds --- */
typedef struct {
    const char *name;
    uint8_t engine, note;
    uint8_t knob[4];                     /* 0..127: where the track's knobs start */
    uint8_t hide[4];                     /* 0..127: the hidden values (0: the engine's plain voice) */
    int8_t trim;                         /* its level against the rest, in dB (0: as the engine makes it) */
} sound_t;
#define NSOUND (NFAMILY * FAMSIZE)
/* MODAL's MATTER: MEMBRANE 12, BAR 38, STRING 64, BELL 90, GLASS 115. SCAPE KIT 1: the eight sounds of SCAPE's
 * first kit, as SCAPE plays them (the plain engines). */
static const sound_t SOUND[NSOUND] = {
    /* KICKS & THUDS */
    {"SUB808", E_SUB, 33, {50, 40, 10, 10}, {90, 0, 0, 0}, 0},
    {"TIGHT", E_SUB, 38, {70, 90, 50, 40}, {0, 0, 0, 40}, 0},
    {"THUD", E_SUB, 40, {30, 60, 0, 30}, {0, 90, 0, 30}, 0},
    {"BOOM", E_SUB, 31, {90, 20, 20, 60}, {100, 0, 30, 0}, 0},
    {"DEEP", E_SUB, 33, {70, 60, 20, 20}, {0, 0, 0, 0}, 0},          /* SCAPE KIT 1 */
    {"TOM LO", E_SUB, 43, {25, 30, 20, 10}, {20, 20, 40, 0}, 0},
    {"TOM HI", E_SUB, 52, {25, 40, 20, 10}, {0, 20, 40, 20}, 0},
    {"DIRT", E_SUB, 36, {80, 70, 60, 127}, {0, 60, 60, 0}, 0},
    /* CLAPS & HATS */
    {"CLAP", E_NOISE, 60, {100, 60, 40, 50}, {0, 0, 0, 0}, 13},        /* SCAPE KIT 1 */
    {"SNAP", E_NOISE, 70, {50, 10, 40, 20}, {40, 40, 20, 0}, 6},
    {"HAT CL", E_NOISE, 96, {0, 0, 20, 8}, {60, 110, 30, 0}, 6},
    {"HAT OP", E_NOISE, 96, {0, 0, 25, 55}, {60, 110, 50, 0}, 5},
    {"SHAKER", E_NOISE, 90, {80, 80, 10, 15}, {40, 90, 60, 60}, 5},
    {"METHAT", E_FM, 100, {110, 127, 60, 20}, {0, 80, 0, 60}, 4},
    {"RESHAT", E_NOISE, 96, {0, 15, 80, 12}, {0, 0, 0, 0}, 5},         /* SCAPE KIT 1 */
    {"RIM", E_MODAL, 76, {38, 100, 20, 0}, {0, 60, 0, 0}, 0},
    /* METALS & BELLS */
    {"PLATE", E_FM, 62, {92, 70, 20, 52}, {0, 0, 0, 0}, 0},
    {"GLASS", E_FM, 79, {116, 40, 70, 60}, {0, 0, 30, 0}, 0},
    {"GONG", E_FM, 43, {40, 60, 40, 96}, {0, 0, 0, 0}, 0},             /* SCAPE KIT 1 */
    {"CLANK", E_FM, 67, {104, 96, 10, 30}, {0, 0, 0, 0}, 0},           /* SCAPE KIT 1 */
    {"BELL", E_MODAL, 72, {90, 70, 100, 0}, {0, 30, 0, 60}, 0},
    {"FMBELL", E_FM, 55, {80, 50, 60, 70}, {0, 0, 0, 0}, 0},            /* SCAPE KIT 1 */
    {"COWBEL", E_FM, 73, {20, 50, 68, 35}, {0, 0, 60, 0}, 0},
    {"ANVIL", E_MODAL, 64, {38, 110, 85, 30}, {40, 0, 0, 30}, 0},
    /* ZAPS & LASERS */
    {"LASER", E_SWEEP, 70, {80, 70, 70, 30}, {0, 0, 0, 0}, 0},
    {"CHIRP", E_SWEEP, 84, {50, 110, 60, 15}, {0, 60, 0, 0}, 0},
    {"RISE", E_SWEEP, 60, {60, 40, 70, 45}, {0, 0, 127, 0}, 0},
    {"DIVE", E_SWEEP, 52, {90, 40, 80, 60}, {0, 0, 0, 0}, 0},           /* SCAPE KIT 1 */
    {"ZAP", E_FOLD, 60, {90, 90, 100, 25}, {0, 0, 0, 30}, 0},
    {"FOLDER", E_FOLD, 48, {110, 40, 40, 55}, {0, 50, 80, 0}, 0},
    {"BUZZ", E_FOLD, 45, {80, 20, 20, 40}, {0, 80, 40, 90}, 0},
    {"AIRZAP", E_SWEEP, 80, {90, 80, 40, 30}, {0, 80, 0, 110}, 0},
    /* PINGS & BLOOPS */
    {"PING", E_PING, 84, {0, 0, 0, 55}, {0, 0, 0, 0}, 0},
    {"BLOOP", E_PING, 60, {60, 20, 0, 40}, {127, 40, 0, 0}, 0},
    {"BLIP", E_PING, 91, {20, 60, 0, 15}, {0, 0, 0, 0}, 0},
    {"BEEP", E_PING, 81, {0, 100, 0, 30}, {0, 0, 30, 0}, 0},
    {"DROP", E_PING, 72, {100, 10, 0, 50}, {0, 60, 0, 0}, 0},
    {"BUBBLE", E_PING, 70, {80, 0, 0, 30}, {127, 0, 0, 100}, 0},
    {"BITPNG", E_PING, 79, {10, 40, 100, 50}, {0, 0, 40, 0}, 0},
    {"CHIME", E_MODAL, 88, {127, 90, 95, 0}, {0, 40, 0, 90}, 0},
    /* TICKS & STRINGS */
    {"TICK", E_MODAL, 96, {38, 100, 0, 0}, {0, 0, 0, 0}, 0},
    {"WOOD", E_MODAL, 70, {38, 60, 25, 20}, {0, 80, 0, 0}, 0},
    {"GLASSTK", E_MODAL, 100, {120, 90, 15, 0}, {0, 0, 0, 60}, 0},
    {"PLUCK", E_MODAL, 64, {64, 90, 55, 40}, {0, 30, 0, 40}, 0},
    {"KOTO", E_MODAL, 67, {64, 100, 70, 15}, {20, 10, 30, 40}, 0},
    {"MARIMB", E_MODAL, 60, {38, 50, 60, 10}, {0, 60, 0, 20}, 0},
    {"KALIMB", E_MODAL, 74, {38, 70, 70, 0}, {60, 40, 0, 30}, 0},
    {"METTCK", E_FM, 90, {127, 100, 30, 0}, {0, 100, 0, 0}, 0},
    /* GLITCH & TEXTURE */
    {"GLITCH", E_GLITCH, 72, {90, 80, 40, 40}, {0, 0, 40, 0}, 0},
    {"BITROT", E_GLITCH, 60, {60, 50, 110, 50}, {0, 20, 20, 0}, 0},
    {"STUTTR", E_GLITCH, 76, {50, 40, 30, 70}, {100, 0, 30, 0}, 0},
    {"GRAIN", E_NOISE, 84, {127, 127, 90, 10}, {60, 0, 100, 0}, 0},
    {"DATA", E_GLITCH, 84, {120, 100, 60, 30}, {0, 0, 80, 60}, 0},
    {"CRACKL", E_NOISE, 84, {80, 100, 0, 20}, {40, 100, 0, 0}, 5},
    {"AIR", E_NOISE, 84, {0, 0, 0, 70}, {40, 60, 100, 0}, 0},
    {"ERROR", E_GLITCH, 66, {30, 127, 127, 25}, {60, 40, 100, 0}, 0},
    /* TONES */
    {"FMTOM", E_FM, 50, {12, 40, 10, 50}, {120, 0, 0, 0}, 0},
    {"TABLA", E_MODAL, 62, {12, 80, 55, 0}, {0, 40, 90, 20}, 0},
    {"KNOCK", E_SUB, 45, {50, 50, 50, 50}, {0, 0, 0, 0}, 0},           /* SCAPE KIT 1 */
    {"KEYS", E_FM, 72, {12, 30, 0, 60}, {0, 0, 0, 0}, 0},
    {"HARMNC", E_PING, 76, {0, 20, 0, 60}, {0, 0, 127, 40}, 0},
    {"STEEL", E_MODAL, 69, {90, 80, 80, 0}, {0, 20, 0, 40}, 0},
    {"TAPZ", E_PING, 67, {40, 30, 30, 20}, {0, 0, 60, 0}, 0},
    {"BOWL", E_MODAL, 57, {90, 40, 120, 0}, {30, 0, 0, 60}, 0},
    /* FM LAB (0.19 test: the new engines; knobs as FMD_KNOB, NZV_KNOB; hide[0] the patch) */
    {"FMKICK", E_FMD, 31, {14, 11, 9, 53}, {0, 0, 0, 0}, 0},
    {"FMPERC", E_FMD, 55, {42, 37, 0, 48}, {1, 0, 0, 0}, 0},
    {"FMSNR", E_FMD, 62, {18, 22, 0, 40}, {2, 0, 0, 0}, 0},
    {"NZTICK", E_NZV, 84, {91, 68, 64, 26}, {0, 0, 0, 0}, 0},
    {"FMMETL", E_FMD, 67, {58, 44, 0, 36}, {3, 0, 0, 0}, 0},
    {"NZGRIT", E_NZV, 62, {74, 44, 64, 41}, {1, 0, 0, 0}, 0},
    {"FMCHRD", E_FMD, 67, {22, 11, 0, 113}, {4, 0, 0, 0}, 0},
    {"FMSUB", E_FMD, 31, {14, 2, 18, 77}, {5, 0, 0, 0}, 0},
    /* LOWS */
    {"THUMP", E_FMD, 31, {14, 6, 9, 53}, {6, 0, 0, 0}, 1},
    {"THWACK", E_FMD, 45, {30, 41, 7, 40}, {7, 0, 0, 0}, -1},
    {"SUBTIK", E_FMD, 26, {14, 0, 0, 69}, {8, 0, 0, 0}, -2},
    {"SINK", E_FMD, 33, {14, 5, 42, 76}, {9, 0, 0, 0}, -1},
    {"DULL", E_FMD, 43, {46, 10, 21, 59}, {10, 0, 0, 0}, 5},
    {"PULSE", E_FMD, 40, {14, 10, 7, 40}, {11, 0, 0, 0}, 2},
    {"ABYSS", E_FMD, 28, {14, 2, 18, 91}, {12, 0, 0, 0}, 0},
    {"GRITLO", E_FMD, 36, {14, 32, 11, 49}, {13, 0, 0, 0}, 3},
    /* BODIES */
    {"BLOCK", E_FMD, 72, {42, 21, 0, 36}, {14, 0, 0, 0}, -1},
    {"HOLLOW", E_FMD, 55, {54, 14, 0, 72}, {15, 0, 0, 0}, 3},
    {"TOM", E_FMD, 47, {18, 16, 14, 72}, {16, 0, 0, 0}, -1},
    {"PIPE", E_FMD, 62, {34, 11, 0, 64}, {17, 0, 0, 0}, -1},
    {"TINE", E_FMD, 67, {50, 29, 0, 79}, {18, 0, 0, 0}, -1},
    {"CLONK", E_FMD, 55, {58, 48, 0, 60}, {19, 0, 0, 0}, -1},
    {"PRISM", E_FMD, 72, {58, 19, 0, 87}, {20, 0, 0, 0}, 2},
    {"RUBBER", E_FMD, 50, {26, 48, 25, 55}, {21, 0, 0, 0}, -1},
    /* TICKS */
    {"PIN", E_NZV, 60, {90, 64, 64, 22}, {2, 0, 0, 0}, 1},
    {"DUST", E_NZV, 60, {75, 15, 64, 70}, {3, 0, 0, 0}, 8},
    {"METTIK", E_NZV, 60, {75, 95, 64, 47}, {4, 0, 0, 0}, -8},
    {"CRACK", E_NZV, 40, {60, 32, 64, 27}, {5, 0, 0, 0}, 5},
    {"FMTIK", E_FMD, 84, {102, 32, 0, 15}, {22, 0, 0, 0}, -1},
    {"SWISH", E_NZV, 60, {90, 32, 48, 64}, {6, 0, 0, 0}, 9},
    {"BITTIK", E_NZV, 60, {60, 82, 112, 33}, {7, 0, 0, 0}, -6},
    {"HATCL", E_NZV, 80, {93, 40, 64, 41}, {8, 0, 0, 0}, 1},
    /* GRAINS */
    {"CRISP", E_FMD, 60, {18, 16, 0, 36}, {23, 0, 0, 0}, -4},
    {"SMEAR", E_NZV, 60, {66, 32, 48, 70}, {9, 0, 0, 0}, 8},
    {"HATOP", E_NZV, 80, {96, 32, 64, 91}, {10, 0, 0, 0}, -4},
    {"EDGE", E_FMD, 70, {58, 32, 0, 24}, {24, 0, 0, 0}, -2},
    {"RISER", E_NZV, 60, {33, 95, 112, 80}, {11, 0, 0, 0}, -8},
    {"FIZZ", E_NZV, 60, {86, 32, 64, 85}, {12, 0, 0, 0}, 0},
    {"GRIME", E_NZV, 50, {69, 64, 64, 66}, {13, 0, 0, 0}, 5},
    {"VOID", E_FMD, 43, {6, 48, 0, 82}, {25, 0, 0, 0}, 2},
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

/* ------------------------------------------------- a track's own sound (0.21) ---
 * A track on FM DRUM or NOISE2 keeps the engine's sixteen parameters itself (track_t.ep), every one turnable: EDIT's
 * SOUND pages, four a page (EP_PAGE), a step's own (four a step), the LFOs. Its sound (SOUND[]) is where they start.
 * The other engines (CLASSIC) keep four knobs, as before. */
enum { ENG_CLASSIC, ENG_FMD, ENG_NZV, NENG };
#define NEP 16u
#define EP_NONE 0xFFu
static uint32_t bank_eng(uint32_t s)
{
    uint32_t e = SOUND[s % NSOUND].engine;
    return e == E_FMD ? ENG_FMD : e == E_NZV ? ENG_NZV : ENG_CLASSIC;
}
static const char *const EP_NAME[NENG][NEP] = {
    {"K1", "K2", "K3", "K4"},
    {"TUNE", "RATIO", "FINE", "INDEX", "I.DECAY", "I.SUS", "FEEDBK", "MODE", "SWEEP", "S.TIME", "DECAY", "DRIVE",
     "NOISE", "N.DECAY", "N.TONE", "CLICK"},
    {"TYPE", "PITCH", "FILTER", "FREQ", "RESO", "SWEEP", "S.TIME", "DECAY", "ATTACK", "DRIVE"},
};
static const uint8_t EP_NPAGE[NENG] = {1, 4, 3};
static const char *const EP_PAGE_NAME[NENG][4] = {{"SOUND"}, {"FM", "MOD", "PITCH", "NOISE"}, {"NOISE", "SHAPE", "AMP"}};
static const uint8_t EP_PAGE[NENG][4][4] = {
    {{0, 1, 2, 3}},
    {{FMD_TUNE, FMD_RATIO, FMD_INDEX, FMD_DECAY}, {FMD_IDEC, FMD_ISUS, FMD_FB, FMD_MODE},
     {FMD_SWEEP, FMD_STIME, FMD_FINE, FMD_DRIVE}, {FMD_NOISE, FMD_NDEC, FMD_NTONE, FMD_CLICK}},
    {{NZV_TYPE, NZV_FREQ, NZV_RESO, NZV_DECAY}, {NZV_FILT, NZV_SWEEP, NZV_STIME, NZV_PITCH},
     {NZV_ATTACK, NZV_DRIVE, EP_NONE, EP_NONE}},
};
static uint32_t bank_ep_used(uint32_t eng, uint32_t p)   /* does the engine have parameter p */
{
    return eng == ENG_FMD ? p < NFMD : eng == ENG_NZV ? p < NNZV : 0u;
}

static void bank_ep_of(uint32_t s, uint8_t *ep)   /* sound s's sixteen: its patch, its knobs on the four they turn */
{
    const sound_t *d = &SOUND[s % NSOUND];
    uint32_t e = bank_eng(s), i;
    for (i = 0; i < NEP; i++)
        ep[i] = 0;
    if (e == ENG_FMD) {
        for (i = 0; i < NFMD; i++)
            ep[i] = FMD_PATCH[d->hide[0] % NFMD_PATCH][i];
        for (i = 0; i < 4u; i++)
            ep[FMD_KNOB[i]] = d->knob[i];
    } else if (e == ENG_NZV) {
        for (i = 0; i < NNZV; i++)
            ep[i] = NZV_PATCH[d->hide[0] % NNZV_PATCH][i];
        for (i = 0; i < 4u; i++)
            ep[NZV_KNOB[i]] = d->knob[i];
    }
}
static void bank_ep_knobs(uint32_t s, const uint8_t *ep, uint8_t *kn)   /* the four a form draws from */
{
    uint32_t e = bank_eng(s), i;
    for (i = 0; i < 4u; i++)
        kn[i] = e == ENG_FMD ? ep[FMD_KNOB[i]] : e == ENG_NZV ? ep[NZV_KNOB[i]] : 0u;
}

/* a parameter's value as EDIT writes it: the named ones by name, TUNE and PITCH in semitones, RATIO as the ratio */
static void bank_ep_text(uint32_t eng, uint32_t p, uint32_t v, char *out)
{
    static const char *const TYPE[4] = {"WHITE", "LFSR", "METAL", "CRACKL"}, *const FILT[3] = {"BP", "HP", "LP"};
    const char *w = 0;
    uint32_t i = 0;
    if (eng == ENG_FMD && p == FMD_MODE)
        w = v >= 64u ? "PARAL" : "SERIES";
    else if (eng == ENG_NZV && p == NZV_TYPE)
        w = TYPE[(v >> 5) & 3u];
    else if (eng == ENG_NZV && p == NZV_FILT)
        w = FILT[v * 3u / 128u];
    else if (eng == ENG_FMD && p == FMD_RATIO) {
        int32_t r = (int32_t)(FMD_RATIOS[(v >> 2) & 31u] * 100.0f + 0.5f);
        ui_num(out, r / 100, 1);
        while (out[i])
            i++;
        out[i++] = '.';
        out[i++] = (char)('0' + r / 10 % 10);
        out[i++] = (char)('0' + r % 10);
        out[i] = 0;
        return;
    } else if ((eng == ENG_FMD && p == FMD_TUNE) || (eng == ENG_NZV && p == NZV_PITCH)) {
        float st = ((float)v - 64.0f) * (eng == ENG_FMD ? 0.1875f : 0.375f);
        int32_t n = (int32_t)(st + (st >= 0.0f ? 0.5f : -0.5f));
        if (n > 0)
            out[i++] = '+';
        ui_num(out + i, n, 1);
        return;
    }
    if (w) {
        while (*w)
            out[i++] = *w++;
        out[i] = 0;
        return;
    }
    ui_num(out, (int32_t)v, 3);
}

/* sound s's engine played from its sixteen (ep: a track's own, its step's and its LFOs' on them) into bus */
static void bank_hit_ep(uint32_t bus, uint32_t s, int32_t note, float vel, const uint8_t *ep)
{
    const sound_t *d = &SOUND[s % NSOUND];
    uint32_t e = bank_eng(s);
    bus %= DSP_NBUS;
    dsp_stamp++;
    bank_choke(bus);
    bus_prev[bus] = dsp_stamp;
    dsp_bus = (uint8_t)bus;
    vel *= fm_exp2f((float)d->trim * 0.16609640f);
    if (e == ENG_FMD)
        fmd_hit(note, vel, ep);
    else if (e == ENG_NZV)
        nzv_hit(note, vel, ep);
}
static const family_t *bank_family(uint32_t s) { return &FAMILY[(s % NSOUND) / FAMSIZE]; }

/* sound s plays into bus: the note, velocity 0..1, the knobs (0..127, the track's own or the sound's), its hidden values */
static void bank_hit(uint32_t bus, uint32_t s, int32_t note, float vel, const uint8_t *knob)   /* into bus (a track's) */
{
    const sound_t *d = &SOUND[s % NSOUND];
    float p[4], h[4];
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        p[i] = (float)knob[i] / 127.0f;
        h[i] = (float)d->hide[i] / 127.0f;
    }
    bus %= DSP_NBUS;
    dsp_stamp++;
    bank_choke(bus);                     /* (older than the hit before: out) */
    bus_prev[bus] = dsp_stamp;
    dsp_bus = (uint8_t)bus;
    ENGINE[d->engine].hit(note, vel * fm_exp2f((float)d->trim * 0.16609640f), p, h);   /* dB to gain */
}
