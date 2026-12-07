/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* The instruments: each one a voice (hit, render), a living glyph and a colour, in one table the app reads. A role
 * plays the ones its tracks name. Each instrument's file: core/inst_*.c. */
#include "dsp.h"

enum { I_METAL, I_KICKS, I_NOISE, I_LASER, I_DRONE, NINST };
#define I_NONE 0xFFu                     /* an empty lane (GHOST, until it is built) */
/* the drums PRESET steps through (the drone and the ghost keep their own tracks) */
static const uint8_t DRUMS[] = {I_METAL, I_KICKS, I_NOISE, I_LASER};
#define NDRUMS (sizeof DRUMS / sizeof DRUMS[0])
static volatile uint32_t inst_hits;      /* every hit of every instrument: the screens see new ones */
static volatile float inst_level[NINST]; /* each one's summed envelope now, for the screens */

#include "inst_metal.c"
#include "inst_kicks.c"
#include "inst_noise.c"
#include "inst_laser.c"
#include "inst_drone.c"

static void drone_hit(int32_t note, float vel, const float *p) { (void)vel; drone_set(1.0f, (float)note, p); }
/* the engines take hidden values (PULSE's sound bank sets them); SCAPE plays their plain voices */
static void metal_hit3(int32_t note, float vel, const float *p) { metal_hit(note, vel, p, 0); }
static void kicks_hit3(int32_t note, float vel, const float *p) { kicks_hit(note, vel, p, 0); }
static void noise_hit3(int32_t note, float vel, const float *p) { noise_hit(note, vel, p, 0); }
static void laser_hit3(int32_t note, float vel, const float *p) { laser_hit(note, vel, p, 0); }

typedef struct {
    const char *name;
    const char *knob[4];
    uint16_t colour;
    void (*hit)(int32_t note, float vel, const float *p);
    void (*glyph)(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo);
    uint8_t def[4];                      /* the knobs' defaults, 0..127 */
} instr_t;

static const instr_t INSTR[NINST] = {
    {"METAL", {"RATIO", "INDEX", "BEND", "DECAY"}, K_VERMILION, metal_hit3, metal_glyph, {72, 96, 20, 40}},
    {"KICKS", {"DROP", "SPEED", "CLICK", "DRIVE"}, K_TAN, kicks_hit3, kicks_glyph, {80, 70, 40, 30}},
    {"NOISE", {"BURSTS", "SPACE", "RESO", "TAIL"}, K_CREAM, noise_hit3, noise_glyph, {0, 40, 30, 30}},
    {"LASER", {"DIVE", "SPEED", "RESO", "DECAY"}, K_COBALT, laser_hit3, laser_glyph, {70, 60, 80, 40}},
    {"DRONE", {"HAZE", "DRIFT", "TONE", "DEPTH"}, K_PALEBLUE, drone_hit, drone_glyph, {60, 40, 50, 60}},
};

static void instr_render(float *l, float *r, uint32_t n)   /* audio interrupt: every instrument's voices */
{
    uint32_t b;
    for (b = 0; b < DSP_NBUS; b++) {     /* (SCAPE: every bus is its one output) */
        bus_l[b] = l;
        bus_r[b] = r;
    }
    metal_render(l, r, n);
    kicks_render(l, r, n);
    noise_render(l, r, n);
    laser_render(l, r, n);
    drone_render(l, r, n);
}

static void instr_panic(void)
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
    drone.level_to = 0.0f;
}
