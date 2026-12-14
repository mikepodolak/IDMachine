/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine's MIDI clock follower, shared by PULSE and SCAPE (the link between the two units: one leads, the other
 * follows its clock). 24 clocks a beat give the tempo, from their spacing, smoothed; with START seen they count bars,
 * and the follower's own clock is sped up or slowed a little (8% at most) until it's where the clocks say. No clock for
 * half a second: the follower's own tempo again (clockin_idle).
 *
 * The audio reads ext_bpm (0: its own tempo) and ext_trim (its clock's speed, 1 in place). START, CONTINUE and STOP,
 * and what playing means, are each instrument's own: it calls clockin_start, clockin_stop and clockin_f8. */
#define CLK_IN 2u                        /* an instrument's clock setting: 0 off, 1 out, 2 in */
static volatile float ext_bpm, ext_trim = 1.0f;   /* (the audio's: the tempo it plays, 0 its own) */
static uint32_t ext_last_t, ext_last_ms, ext_ticks, ext_ring[24], ext_n;   /* (the last 24 clocks' times: a beat) */
static float ext_dt;
static uint8_t ext_run;                  /* START seen: the clocks count bars */

static void clockin_start(int from_top)  /* START (from_top) or CONTINUE */
{
    if (from_top)
        ext_ticks = 0;
    ext_run = 1;
    ext_trim = 1.0f;
}

static void clockin_stop(void)
{
    ext_run = 0;
}

/* a clock (F8) at t (MIDI time, PLAT_TICKS_PER_US a microsecond), now_ms the main clock; playing, bar_n (bars since
 * PLAY, from 1; 0 before the first) and bar_frac where the follower is */
static void clockin_f8(uint32_t t, uint32_t now_ms, int playing, uint32_t bar_n, float bar_frac)
{
    if (!ext_last_ms || now_ms - ext_last_ms >= 500u)
        ext_n = 0;                       /* (a clock after a gap: counting again) */
    if (ext_n >= 24u) {                  /* a beat's clocks: the tempo from their span, smoothed a little */
        float dt = (float)(t - ext_ring[ext_n % 24u]) / 24.0f;
        ext_dt = ext_dt > 0.0f ? ext_dt + (dt - ext_dt) * 0.25f : dt;
        ext_bpm = fm_clampf(60.0f * 1e6f * (float)PLAT_TICKS_PER_US / 24.0f / ext_dt, 30.0f, 300.0f);
    }
    ext_ring[ext_n++ % 24u] = t;
    ext_last_t = t;
    ext_last_ms = now_ms;
    if (ext_run && playing) {            /* the place: where the clocks say, against where the follower is */
        float want = (float)ext_ticks / 96.0f, at = (float)bar_n - 1.0f + bar_frac, err = want - at;
        ext_ticks++;
        if (bar_n == 0u)                 /* (the very first: it starts there) */
            err = 0.0f;
        ext_trim = 1.0f + fm_clampf(err * 4.0f, -0.08f, 0.08f);
    }
}

/* (each frame) not following (follow 0), or no clock for half a second: the follower's own tempo again */
static void clockin_idle(int follow, uint32_t now_ms)
{
    if (ext_bpm > 0.0f && (!follow || now_ms - ext_last_ms > 500u)) {
        ext_bpm = 0.0f;
        ext_trim = 1.0f;
        ext_dt = 0.0f;
        ext_last_ms = 0;
        ext_n = 0;
    }
}
