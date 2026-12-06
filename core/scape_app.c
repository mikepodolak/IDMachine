/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine: the app both roles share. A role's app.c defines IDM_PULSE or IDM_SCAPE and includes this.
 * Part of fm1-base's unity build, after the platform: gfx.c (cv_*), announce.c (ann_*) and lib/touch are in scope.
 *
 * Every track plays at once. A track is one lane (PULSE: 8 tracks) or, for SCAPE's two kits, eight lanes: each lane
 * an instrument with its own knobs, length, Euclidean fill, rotation and rate (polymetric kits). SCAPE's third and
 * fourth tracks are the DRONE and the GHOST.
 *
 * The encoders mean the same everywhere:  SELECT the page   ALGO the track   PRESET the instrument   K1..K4 the page
 *   HOME  1 OVERVIEW  K: TEMPO SWING ROOT FILTER          keys play the track (a kit: a sound a key)
 *         2 MIXER     K: four tracks' levels               white keys mute tracks
 *         3 RANDOM    K: DEPTH SCOPE TARGET DRIFT          any key rolls, SEL undoes
 *   EDIT  1 SOUND     K: the instrument's knobs            keys play (a kit: pick and play a sound)
 *         2 SEQUENCE  K: LENGTH FILL ROTATE RATE
 *   PLAY the clock, SAVE keeps everything. */
#include "fastmath.h"
#include "ui.c"
#include "instr.c"

#if defined(IDM_PULSE)
#define IDM_ROLE "PULSE"
#define NTRACK 8
#define NLANE 8
#define MAXLEN 32
#elif defined(IDM_SCAPE)
#define IDM_ROLE "SCAPE"
#define NTRACK 4
#define NLANE 18                         /* KIT 1: 0..7, KIT 2: 8..15, DRONE: 16, GHOST: 17 */
#define MAXLEN 16
#else
#error "a role's app.c defines IDM_PULSE or IDM_SCAPE"
#endif
#define IDM_VERSION "0.4 TRACKS"

/* ------------------------------------------------------------------ settings --- */
typedef struct {
    uint8_t instr, note, len, fill, rot, rate, level, mute;
    uint8_t knob[4];                     /* its instrument's knobs, 0..127 */
} lane_t;
typedef struct {
    uint32_t magic;
    lane_t lane[NLANE];
    uint8_t tlevel[NTRACK], tmute[NTRACK], pad[NTRACK];   /* each track's level and mute; a kit's chosen sound */
    uint8_t bpm, swing, root, cutoff;    /* HOME 1 */
    uint8_t rnd_depth, rnd_scope, rnd_target, drift;      /* HOME 3 */
    uint8_t sel, rsv[3];
} settings_t;
#define SET_MAGIC (0x49444D40u + NLANE)
static settings_t set;
static uint8_t set_dirty;

static const uint8_t RATE_DIV[4] = {4, 3, 2, 1};          /* 32nds a step: 1/2, 2/3, 1, 2 times the 16th */
static const char *const RATE_NAME[4] = {"1/2", "2/3", "1", "2"};
static const char *const SCOPE_NAME[4] = {"SOUND", "PATTRN", "LENGTH", "ALL"};
static const char *const TARGET_NAME[2] = {"TRACK", "ALL"};

#define L(i, n, len, f, r, rt, a, b, c, d) {i, n, len, f, r, rt, 112, 0, {a, b, c, d}}
static const lane_t LANE_DEF[NLANE] = {
#if defined(IDM_PULSE)
    L(I_KICKS, 36, 16, 4, 0, 2, 84, 74, 36, 40),    /* T1 the kick */
    L(I_NOISE, 64, 13, 3, 2, 2, 100, 50, 30, 40),   /* T2 claps */
    L(I_METAL, 62, 11, 5, 1, 2, 92, 70, 20, 52),    /* T3 bells and plates */
    L(I_LASER, 70, 7, 3, 0, 2, 80, 70, 90, 36),     /* T4 zaps */
    L(I_METAL, 79, 9, 2, 3, 2, 116, 40, 70, 60),    /* T5 glass */
    L(I_NOISE, 96, 16, 9, 1, 2, 0, 20, 70, 10),     /* T6 hats */
    L(I_KICKS, 43, 12, 2, 5, 1, 40, 30, 80, 70),    /* T7 a low tom, at 2/3 */
    L(I_LASER, 84, 10, 3, 4, 3, 30, 110, 60, 8),    /* T8 blips, at double speed */
#else
    L(I_KICKS, 33, 16, 3, 0, 2, 70, 60, 20, 20),    /* KIT 1: a low kick */
    L(I_METAL, 43, 16, 2, 4, 2, 40, 60, 40, 96),    /*        a gong */
    L(I_NOISE, 60, 12, 1, 6, 2, 100, 60, 40, 50),   /*        a clap */
    L(I_METAL, 55, 10, 3, 1, 2, 80, 50, 60, 70),    /*        a bell */
    L(I_LASER, 52, 14, 2, 3, 2, 90, 40, 80, 60),    /*        a dive */
    L(I_NOISE, 96, 16, 5, 2, 2, 0, 15, 80, 12),     /*        a hat */
    L(I_METAL, 67, 7, 2, 0, 2, 104, 96, 10, 30),    /*        a clank */
    L(I_KICKS, 45, 9, 0, 0, 2, 50, 50, 50, 50),     /*        (empty) */
    L(I_METAL, 72, 12, 7, 2, 2, 104, 96, 10, 30),   /* KIT 2: bright clank */
    L(I_METAL, 84, 9, 4, 1, 2, 120, 80, 90, 20),    /*        ticks */
    L(I_LASER, 76, 11, 3, 0, 3, 60, 90, 100, 20),   /*        zaps at double speed */
    L(I_NOISE, 90, 13, 4, 3, 2, 30, 20, 100, 8),    /*        pitched noise */
    L(I_METAL, 60, 5, 2, 0, 2, 20, 110, 30, 40),    /*        a growl */
    L(I_KICKS, 50, 15, 2, 7, 2, 120, 100, 90, 10),  /*        a zap kick */
    L(I_LASER, 64, 16, 1, 8, 1, 127, 20, 70, 90),   /*        a long fall at 2/3 */
    L(I_NOISE, 70, 8, 0, 0, 2, 0, 0, 0, 0),         /*        (empty) */
    L(I_DRONE, 38, 16, 2, 0, 2, 60, 40, 50, 60),    /* DRONE: each hit moves the chord's root */
    L(I_NONE, 60, 16, 0, 0, 2, 0, 0, 0, 0),         /* GHOST: designed later */
#endif
};

/* the tracks' lanes */
static uint32_t trk_lane0(uint32_t t)
{
#if defined(IDM_SCAPE)
    return t < 2u ? t * 8u : 16u + (t - 2u);
#else
    return t;
#endif
}
static uint32_t trk_npad(uint32_t t)
{
#if defined(IDM_SCAPE)
    return t < 2u ? 8u : 1u;
#else
    (void)t;
    return 1u;
#endif
}
static uint32_t lane_trk(uint32_t l)
{
#if defined(IDM_SCAPE)
    return l < 16u ? l / 8u : 2u + (l - 16u);
#else
    return l;
#endif
}
static uint32_t cur_lane_i(void) { return trk_lane0(set.sel) + (trk_npad(set.sel) > 1u ? set.pad[set.sel] : 0u); }
static lane_t *cur_lane(void) { return &set.lane[cur_lane_i()]; }

static void idm_settings_defaults(void)
{
    uint32_t i;
    set.magic = SET_MAGIC;
    for (i = 0; i < NLANE; i++)
        set.lane[i] = LANE_DEF[i];
    for (i = 0; i < NTRACK; i++) {
        set.tlevel[i] = 104;
        set.tmute[i] = 0;
        set.pad[i] = 0;
    }
    set.bpm = 132;
    set.swing = 0;
    set.root = 12;
    set.cutoff = 127;
    set.rnd_depth = 48;
    set.rnd_scope = 0;
    set.rnd_target = 0;
    set.drift = 0;
    set.sel = 0;
}

static int idm_settings_ok(void)
{
    uint32_t i, k;
    if (set.magic != SET_MAGIC || set.bpm < 60u || set.bpm > 200u || set.sel >= NTRACK || set.root > 24u
        || set.swing > 127u || set.cutoff > 127u || set.rnd_scope > 3u || set.rnd_target > 1u)
        return 0;
    for (i = 0; i < NTRACK; i++)
        if (set.pad[i] >= trk_npad(i) || set.tlevel[i] > 127u)
            return 0;
    for (i = 0; i < NLANE; i++) {
        const lane_t *s = &set.lane[i];
        if ((s->instr >= NINST && s->instr != I_NONE) || s->len < 1u || s->len > MAXLEN || s->fill > s->len
            || s->rot >= s->len || s->rate > 3u)
            return 0;
        for (k = 0; k < 4u; k++)
            if (s->knob[k] > 127u)
                return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------- the clock --- */
static int idm_hit_at(const lane_t *s, uint32_t i)        /* Euclid: fill hits spread over len, rotated */
{
    return s->fill && ((i + s->rot) * s->fill) % s->len < s->fill;
}

static volatile uint8_t playing;
static volatile uint32_t tick_n;        /* 32nds since PLAY */
static uint8_t lane_pos[NLANE];          /* each lane's next step */
static volatile uint32_t trk_hits[NTRACK];   /* each track's hits so far: the screens see new ones */
static volatile float trk_pulse[NTRACK]; /* each track's last hit, falling: its glyph pulses */
static float tick_acc;
static const int8_t DRONE_ROOTS[4] = {0, -2, 3, -5};   /* the drone's chord moves through these, a step per hit */
static uint32_t drone_step;

static void idm_knobs(const lane_t *s, float *p)
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        p[i] = (float)s->knob[i] / 127.0f;
}
static int32_t idm_root(void) { return (int32_t)set.root - 12; }

static void idm_tick(void)               /* audio interrupt: one 32nd */
{
    uint32_t l;
    float p[4];
    for (l = 0; l < NLANE; l++) {
        lane_t *s = &set.lane[l];
        uint32_t t = lane_trk(l), pos;
        if (tick_n % RATE_DIV[s->rate])
            continue;
        pos = lane_pos[l] % s->len;
        lane_pos[l] = (uint8_t)((pos + 1u) % s->len);
        if (s->instr == I_NONE || !idm_hit_at(s, pos) || set.tmute[t] || s->mute)
            continue;
        trk_hits[t]++;
        trk_pulse[t] = 1.0f;
        if (s->instr == I_DRONE) {
            drone_step++;
            continue;
        }
        idm_knobs(s, p);
        INSTR[s->instr].hit((int32_t)s->note + idm_root(),
                            (pos == 0u ? 0.95f : 0.7f + 0.1f * (float)(pos % 3u)) * (float)s->level / 127.0f
                                * (float)set.tlevel[t] / 127.0f,
                            p);
    }
}

static void idm_clock_block(uint32_t n)
{
    float base = SR * 60.0f / ((float)set.bpm * 8.0f), sw = (float)set.swing / 127.0f * 0.33f, p[4];
    uint32_t l;
    for (l = 0; l < NLANE; l++)          /* the drone holds while the clock runs */
        if (set.lane[l].instr == I_DRONE) {
            const lane_t *s = &set.lane[l];
            idm_knobs(s, p);
            drone_set(playing && !set.tmute[lane_trk(l)] ? 1.0f : (playing ? 0.0f : drone.level_to),
                      (float)s->note + (float)idm_root() + DRONE_ROOTS[drone_step & 3u], p);
        }
    for (l = 0; l < NTRACK; l++)
        trk_pulse[l] *= 0.93f;
    if (!playing)
        return;
    tick_acc += (float)n;
    for (;;) {                           /* swing: the first 16th of each pair longer, the second shorter */
        float len = base * ((tick_n >> 1 & 1u) == 0u ? 1.0f + sw : 1.0f - sw);
        if (tick_acc < len)
            break;
        tick_acc -= len;
        idm_tick();
        tick_n++;
    }
}

/* ------------------------------------------------------------------ the sound --- */
static float buf_l[APP_BLOCK], buf_r[APP_BLOCK];
static float gain_now;
static svf_t master_f[2];
#define SCOPE_N 224
static int8_t scope[SCOPE_N];            /* the latest block's output, for the pages */

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i;
    float gain = (float)master_q12 / 4096.0f * 8300000.0f, g = 0.0f;
    int filt = set.cutoff < 127u;
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    idm_clock_block(n);
    for (i = 0; i < n; i++)
        buf_l[i] = buf_r[i] = 0.0f;
    instr_render(buf_l, buf_r, n);
    if (filt)                            /* FILTER: the master low-pass, 120 Hz .. open */
        g = svf_g(120.0f * fm_exp2f((float)set.cutoff / 127.0f * 7.4f));
    for (i = 0; i < n; i++) {
        float l = buf_l[i], r = buf_r[i];
        if (filt) {
            l = svf_run(&master_f[0], l, g, 1.1f).lp;
            r = svf_run(&master_f[1], r, g, 1.1f).lp;
        }
        l = fm_tanhf(l * 1.6f);          /* a soft ceiling */
        r = fm_tanhf(r * 1.6f);
        if (i < SCOPE_N)
            scope[i] = (int8_t)((l + r) * 60.0f);
        gain_now += (gain - gain_now) * 0.004f;
        lr[2 * i] = (int32_t)(l * gain_now);
        lr[2 * i + 1] = (int32_t)(r * gain_now);
    }
}

void app_panic(void)
{
    playing = 0;
    instr_panic();
}

void app_init(void)
{
    if (plat_store_load(OBJ_SETTINGS, &set, sizeof set) != (int)sizeof set || !idm_settings_ok())
        idm_settings_defaults();
}

/* ------------------------------------------------------------- randomness --- */
static uint32_t idm_seed = 0x1D3A5u;
static uint32_t idm_rand(void)
{
    idm_seed ^= idm_seed << 13;
    idm_seed ^= idm_seed >> 17;
    idm_seed ^= idm_seed << 5;
    return idm_seed;
}
static int32_t idm_rand_pm(int32_t span) { return span > 0 ? (int32_t)(idm_rand() % (uint32_t)(2 * span + 1)) - span : 0; }

static lane_t undo_lane[NLANE];
static uint8_t undo_ok;

static void idm_roll_lane(lane_t *s, float d, uint32_t scope)
{
    uint32_t k;
    if (s->instr == I_NONE)
        return;
    if (scope == 0u || scope == 3u)      /* SOUND: the four knobs */
        for (k = 0; k < 4u; k++)
            s->knob[k] = (uint8_t)clamp((int32_t)s->knob[k] + idm_rand_pm((int32_t)(64.0f * d)), 0, 127);
    if (scope == 2u || scope == 3u) {    /* LENGTH */
        s->len = (uint8_t)clamp((int32_t)s->len + idm_rand_pm((int32_t)((float)s->len * d)), 2, MAXLEN);
        if (s->fill > s->len)
            s->fill = s->len;
        if (s->rot >= s->len)
            s->rot = 0;
    }
    if ((scope == 1u || scope == 3u) && s->fill) {   /* PATTERN: fill and rotation (an empty lane stays empty) */
        s->fill = (uint8_t)clamp((int32_t)s->fill + idm_rand_pm((int32_t)((float)s->len * 0.5f * d + 0.5f)), 1, s->len);
        s->rot = (uint8_t)(((int32_t)s->rot + idm_rand_pm((int32_t)((float)s->len * d))) % (int32_t)s->len + s->len) % s->len;
    }
}

static void idm_roll(void)               /* HOME 3: a key rolls the dice, at DEPTH, over SCOPE, for TARGET */
{
    float d = (float)set.rnd_depth / 127.0f;
    uint32_t i;
    for (i = 0; i < NLANE; i++)
        undo_lane[i] = set.lane[i];
    undo_ok = 1;
    idm_seed ^= plat_ms() * 2654435761u;
    for (i = 0; i < NLANE; i++)
        if (set.rnd_target == 1u || lane_trk(i) == set.sel)
            idm_roll_lane(&set.lane[i], d, set.rnd_scope);
    set_dirty = 1;
}

static void idm_drift(void)              /* each bar: DRIFT nudges the knobs and turns the rotations a little */
{
    float d = (float)set.drift / 127.0f;
    uint32_t i;
    if (d <= 0.0f)
        return;
    for (i = 0; i < NLANE; i++) {
        lane_t *s = &set.lane[i];
        if (s->instr == I_NONE || !s->fill)
            continue;
        if ((float)(idm_rand() % 1000u) < d * 450.0f)
            s->knob[idm_rand() & 3u] = (uint8_t)clamp((int32_t)s->knob[idm_rand() & 3u] + idm_rand_pm(5), 0, 127);
        if ((float)(idm_rand() % 1000u) < d * 140.0f)
            s->rot = (uint8_t)((s->rot + 1u) % s->len);
    }
}

/* ------------------------------------------------------------------------ UI --- */
#define SPLASH_MS 1800u
enum { CTX_HOME, CTX_EDIT };
enum { HP_OVERVIEW, HP_MIXER, HP_RANDOM, NHOME };
enum { EP_SOUND, EP_SEQ, NEDIT };
static const char *const HOME_PAGE[NHOME] = {"OVERVIEW", "MIXER", "RANDOM"};
static const char *const EDIT_PAGE[NEDIT] = {"SOUND", "SEQUENCE"};
#define NWAVE 6
static struct {
    uint32_t keys, btn, boot;
    uint32_t knob_at;                    /* a knob turned: its readout lit for a moment */
    int32_t knob_last;
    char msg[2][20];
    uint32_t msg_until;
    uint32_t wave_t[NWAVE];              /* the sound page: waves the hits sent out (when, 0 = none) */
    uint32_t wave_next;
    uint32_t hits_seen;                  /* the selected track's hits at the last frame */
    uint8_t ctx, page[2], redraw;
} ui;

void app_say(const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < 19u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 19u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1200u;
    ui.redraw = 1;
    if (ann_on()) {
        char t[44];
        uint32_t n = 0;
        for (i = 0; ui.msg[0][i] && n < 20u; i++)
            t[n++] = ui.msg[0][i];
        t[n++] = ' ';
        for (i = 0; ui.msg[1][i] && n < 42u; i++)
            t[n++] = ui.msg[1][i];
        t[n] = 0;
        ann_say(t, 0, ANN_NOW);
    }
}

static void idm_wave(void)
{
    uint32_t now = plat_ms();
    ui.wave_t[ui.wave_next] = now ? now : 1u;
    ui.wave_next = (ui.wave_next + 1u) % NWAVE;
}

static const char *lane_name(const lane_t *s) { return s->instr == I_NONE ? "GHOST" : INSTR[s->instr].name; }
static uint16_t lane_colour(const lane_t *s) { return s->instr == I_NONE ? K_DIM : INSTR[s->instr].colour; }

static void trk_label(char *t, uint32_t tr)   /* "T3", or SCAPE's "K1" "K2" "DR" "GH" */
{
#if defined(IDM_SCAPE)
    static const char *const N[4] = {"K1", "K2", "DR", "GH"};
    t[0] = N[tr][0];
    t[1] = N[tr][1];
#else
    t[0] = 'T';
    t[1] = (char)('1' + tr);
#endif
    t[2] = 0;
}

static void idm_say_track(void)
{
    char t[20], n[4];
    const char *nm = lane_name(cur_lane());
    uint32_t i = 3;
    trk_label(n, set.sel);
    t[0] = n[0];
    t[1] = n[1];
    t[2] = ' ';
    while (*nm && i < 18u)
        t[i++] = *nm++;
    t[i] = 0;
    app_say(t, trk_npad(set.sel) > 1u ? "KIT" : "");
}

static int white_index(uint32_t k)       /* the key's place among the white keys, or -1 */
{
    static const uint8_t WK[16] = PLAT_WHITE_KEYS;
    int i;
    for (i = 0; i < 16; i++)
        if (WK[i] == k)
            return i;
    return -1;
}

static void idm_play_key(uint32_t k, uint32_t vel)
{
    lane_t *s;
    float p[4];
    int w = white_index(k);
    if (trk_npad(set.sel) > 1u) {        /* a kit: the first eight white keys pick and play its sounds */
        if (w < 0 || w >= 8)
            return;
        set.pad[set.sel] = (uint8_t)w;
        ui.knob_last = -1;
    }
    s = cur_lane();
    if (s->instr == I_NONE)
        return;
    idm_knobs(s, p);
    if (s->instr == I_DRONE) {           /* the drone: a key moves its root (and starts it, stopped) */
        s->note = (uint8_t)clamp((int32_t)s->note - 12 + (int32_t)k, 24, 72);
        if (!playing)
            drone_set(1.0f, (float)s->note + (float)idm_root(), p);
    } else {
        int32_t note = trk_npad(set.sel) > 1u ? (int32_t)s->note : (int32_t)s->note - 12 + (int32_t)k;
        INSTR[s->instr].hit(note + idm_root(), 0.35f + 0.65f * (float)vel / 127.0f, p);
    }
    trk_pulse[set.sel] = 1.0f;
    idm_wave();
}

static void idm_knob(uint32_t i, int32_t e)   /* K1..K4: whatever the page shows */
{
    lane_t *s = cur_lane();
    if (ui.ctx == CTX_HOME) {
        switch (ui.page[CTX_HOME]) {
        case HP_OVERVIEW:
            if (i == 0u)
                set.bpm = (uint8_t)clamp((int32_t)set.bpm + e, 60, 200);
            else if (i == 1u)
                set.swing = (uint8_t)clamp((int32_t)set.swing + e * 4, 0, 127);
            else if (i == 2u)
                set.root = (uint8_t)clamp((int32_t)set.root + e, 0, 24);
            else
                set.cutoff = (uint8_t)clamp((int32_t)set.cutoff + e * 4, 0, 127);
            break;
        case HP_MIXER: {
            uint32_t t = (set.sel / 4u) * 4u + i;
            if (t < NTRACK)
                set.tlevel[t] = (uint8_t)clamp((int32_t)set.tlevel[t] + e * 4, 0, 127);
            break;
        }
        default:
            if (i == 0u)
                set.rnd_depth = (uint8_t)clamp((int32_t)set.rnd_depth + e * 4, 0, 127);
            else if (i == 1u)
                set.rnd_scope = (uint8_t)clamp((int32_t)set.rnd_scope + (e > 0 ? 1 : -1), 0, 3);
            else if (i == 2u)
                set.rnd_target = (uint8_t)clamp((int32_t)set.rnd_target + (e > 0 ? 1 : -1), 0, 1);
            else
                set.drift = (uint8_t)clamp((int32_t)set.drift + e * 4, 0, 127);
            break;
        }
    } else if (s->instr != I_NONE) {
        if (ui.page[CTX_EDIT] == EP_SOUND)
            s->knob[i] = (uint8_t)clamp((int32_t)s->knob[i] + e * 2, 0, 127);
        else if (i == 0u) {
            s->len = (uint8_t)clamp((int32_t)s->len + e, 1, MAXLEN);
            if (s->fill > s->len)
                s->fill = s->len;
            if (s->rot >= s->len)
                s->rot = 0;
        } else if (i == 1u)
            s->fill = (uint8_t)clamp((int32_t)s->fill + e, 0, s->len);
        else if (i == 2u)
            s->rot = (uint8_t)(((int32_t)s->rot + e % (int32_t)s->len + s->len) % s->len);
        else
            s->rate = (uint8_t)clamp((int32_t)s->rate + (e > 0 ? 1 : -1), 0, 3);
    }
    set_dirty = 1;
    ui.knob_at = plat_ms();
    ui.knob_last = (int32_t)i;
    ui.redraw = 1;
}

static void idm_input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    touch_poll();
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {
        uint32_t bit = 1u << k;
        int w;
        if (!(keys & bit) || (ui.keys & bit))
            continue;
        w = white_index(k);
        if (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_MIXER) {   /* the mixer: white keys mute tracks */
            if (w >= 0 && w < NTRACK) {
                set.tmute[w] ^= 1u;
                set_dirty = 1;
                ui.redraw = 1;
            }
        } else if (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_RANDOM) {
            idm_roll();
            app_say("ROLLED", SCOPE_NAME[set.rnd_scope]);
        } else
            idm_play_key(k, touch_vel(k));
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (k == B_PLAY) {
            if (!playing) {
                uint32_t l;
                tick_acc = 1e9f;         /* the first step at once */
                tick_n = 0;
                for (l = 0; l < NLANE; l++)
                    lane_pos[l] = 0;
            } else
                drone.level_to = 0.0f;
            playing = (uint8_t)!playing;
            app_say(playing ? "PLAY" : "STOP", "");
        } else if (k == B_SAVE) {
            if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
                set_dirty = 0;
                app_say("SAVED", "");
            } else
                app_say("SAVE", "FAILED");
        } else if (k == B_EDIT || k == B_HOME) {
            ui.ctx = k == B_EDIT ? CTX_EDIT : CTX_HOME;
            ui.knob_last = -1;
            ui.redraw = 1;
            if (ann_on())
                ann_say(ui.ctx == CTX_EDIT ? lane_name(cur_lane()) : IDM_ROLE, 0, ANN_NOW);
        } else if (k == B_SEL && ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_RANDOM) {
            if (undo_ok) {
                for (e = 0; e < NLANE; e++)
                    set.lane[e] = undo_lane[e];
                undo_ok = 0;
                app_say("UNDONE", "");
            }
        } else if (k == B_FX || k == B_LFO || k == B_ENV || k == B_ARP || k == B_GLO || k == B_REC || k == B_SEQ) {
            static const char *const NAME[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE",
                                                 "ARP", "SEQ", "PLAY", "REC", "OCT-", "OCT+"};
            app_say(NAME[k], "COMING");
        }
    }
    if ((e = plat_enc(EN_SELECT)) != 0) {   /* SELECT: the page */
        uint32_t n = ui.ctx == CTX_HOME ? NHOME : NEDIT;
        ui.page[ui.ctx] = (uint8_t)(((int32_t)ui.page[ui.ctx] + e % (int32_t)n + (int32_t)n) % (int32_t)n);
        ui.knob_last = -1;
        ui.redraw = 1;
        if (ann_on())
            ann_say(ui.ctx == CTX_HOME ? HOME_PAGE[ui.page[0]] : EDIT_PAGE[ui.page[1]], 0, ANN_NOW);
    }
    if ((e = plat_enc(EN_ALGO)) != 0) {     /* ALGO: the track */
        set.sel = (uint8_t)(((int32_t)set.sel + e % NTRACK + NTRACK) % NTRACK);
        ui.knob_last = -1;
        idm_say_track();
    }
    if ((e = plat_enc(EN_PRESET)) != 0) {   /* PRESET: the instrument this track (or kit sound) plays */
        lane_t *s = cur_lane();
        if (s->instr != I_NONE && s->instr != I_DRONE) {
            uint32_t d, at = 0;
            for (d = 0; d < NDRUMS; d++)
                if (DRUMS[d] == s->instr)
                    at = d;
            at = (uint32_t)(((int32_t)at + e % (int32_t)NDRUMS + (int32_t)NDRUMS) % (int32_t)NDRUMS);
            s->instr = DRUMS[at];
            for (d = 0; d < 4u; d++)
                s->knob[d] = INSTR[s->instr].def[d];
            set_dirty = 1;
            app_say("INSTRUMENT", INSTR[s->instr].name);
        }
    }
    for (k = EN_K1; k <= EN_K4; k++)
        if ((e = plat_enc((int)k)) != 0)
            idm_knob(k - EN_K1, e);
    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1;
    ui.keys = keys;
    ui.btn = btn;
    plat_glow(1);
    {                                    /* LEDs: the mixer's mutes on the white keys, else the keys held */
        uint32_t lk = keys;
        if (ui.ctx == CTX_HOME && ui.page[CTX_HOME] == HP_MIXER) {
            static const uint8_t WK[16] = PLAT_WHITE_KEYS;
            for (k = 0; k < NTRACK; k++)
                if (!set.tmute[k])
                    lk |= 1u << WK[k];
        }
        plat_leds(btn | (playing ? 1u << B_PLAY : 0u) | (set_dirty ? 1u << B_SAVE : 0u)
                      | (ui.ctx == CTX_EDIT ? 1u << B_EDIT : 1u << B_HOME),
                  lk);
    }
}

void app_input_only(void) { idm_input(); }

/* ================================================================ the screens === */
static int idm_knob_lit(uint32_t i) { return (int32_t)i == ui.knob_last && plat_ms() - ui.knob_at < 600u; }

static void idm_header(const char *where, const char *page, uint16_t pc, uint32_t pi, uint32_t pn)
{
    char t[8];
    uint32_t i;
    ui_text(8, 7, 1, IDM_ROLE, K_CYAN);
    ui_text(44, 7, 1, where, K_MID);
    ui_text(44 + ui_text_w(where, 1) + 6, 7, 1, page, pc);
    for (i = 0; i < pn; i++)             /* the page dots */
        cv_rect(170 + 5 * (int32_t)i, 9, 3, 3, i == pi ? K_INK : K_DIM);
    ui_num(t, set.bpm, 3);
    ui_text_r(232, 7, 1, t, playing ? K_AMBER : K_MID);
    cv_rect(8, 19, 224, 1, K_FAINT);
    if (plat_ms() < ui.msg_until) {      /* a message over the header for a moment */
        cv_rect(0, 0, 240, 19, K_BG);
        ui_text(8, 7, 1, ui.msg[0], K_INK);
        ui_text(8 + ui_text_w(ui.msg[0], 1) + 8, 7, 1, ui.msg[1], K_AMBER);
    }
}

static void idm_trk_tag(int32_t x, int32_t y, uint32_t t)
{
    char s[3];
    trk_label(s, t);
    ui_text(x, y, 1, s, lane_colour(&set.lane[trk_lane0(t)]));
}

/* four values as data, K1..K4 lit as they turn */
static void idm_kv(int32_t x, int32_t y, int32_t w, const char *const *names, const char *const *vals)
{
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        int lit = idm_knob_lit(i);
        ui_text(x, y + 12 * (int32_t)i, 1, names[i], lit ? K_INK : K_MID);
        ui_text_r(x + w, y + 12 * (int32_t)i, 1, vals[i], lit ? K_AMBER : K_INK);
    }
}

static void idm_sel_glyph(int32_t x, int32_t y, float r)   /* the selected track's sign, pulsing */
{
    const lane_t *s = cur_lane();
    float p[4], pu = trk_pulse[set.sel];
    if (s->instr == I_NONE) {
        ui_circle(x, y, (int32_t)(r * 0.5f), K_DIM);
        return;
    }
    idm_knobs(s, p);
    INSTR[s->instr].glyph(x, y, r, p, pu, pu > 0.3f ? K_INK : INSTR[s->instr].colour, K_DIM);
}

/* ---- HOME 1: every track playing ---- */
#if defined(IDM_PULSE)
static void idm_tracks_view(void)        /* eight rings, outer T1 .. inner T8, each its own node count */
{
    static const int32_t R[NTRACK] = {78, 69, 60, 51, 42, 33, 24, 15};
    int32_t cx = 84, cy = 118, t, i;
    for (t = 0; t < NTRACK; t++) {
        const lane_t *s = &set.lane[t];
        uint16_t col = lane_colour(s);
        uint32_t cur = (lane_pos[t] + s->len - 1u) % s->len;
        int sel = (uint32_t)t == set.sel, muted = set.tmute[t];
        ui_circle(cx, cy, R[t], sel ? K_CYAN : K_CYAN_DIM);
        for (i = 0; i < s->len; i++) {
            int32_t x, y, hit = idm_hit_at(s, (uint32_t)i);
            int now = playing && (uint32_t)i == cur;
            ui_polar(cx, cy, (float)R[t], (float)i / (float)s->len, &x, &y);
            if (now)
                ui_disc(x, y, hit ? 3 : 2, hit && !muted ? K_INK : K_MID);
            else if (hit)
                ui_disc(x, y, sel ? 2 : 1, muted ? K_DIM : col);
        }
    }
    idm_trk_tag(cx - 5, cy - 3, set.sel);
}
#else
static void idm_tracks_view(void)        /* the kits as dot matrices (a row a sound, as long as its lane), the drone's
                                          * chord, the ghost to come */
{
    uint32_t t, r, i;
    for (t = 0; t < 2u; t++) {
        int32_t y0 = 30 + 52 * (int32_t)t;
        idm_trk_tag(8, y0, t);
        ui_text(24, y0, 1, t == set.sel ? "KIT" : "KIT", t == set.sel ? K_INK : K_MID);
        for (r = 0; r < 8u; r++) {
            const lane_t *s = &set.lane[t * 8u + r];
            uint16_t col = lane_colour(s);
            uint32_t cur = (lane_pos[t * 8u + r] + s->len - 1u) % s->len;
            int32_t y = y0 + 11 + 5 * (int32_t)r;
            if (t == set.sel && r == set.pad[t])
                cv_rect(4, y, 2, 4, K_INK);
            for (i = 0; i < s->len; i++) {
                int hit = idm_hit_at(s, i), now = playing && i == cur;
                uint16_t c = now ? (hit ? K_INK : K_MID) : hit ? (set.tmute[t] ? K_DIM : col) : K_FAINT;
                cv_rect(8 + 9 * (int32_t)i, y, 7, 4, c);
            }
        }
    }
    {
        int32_t y = 134, k;
        float lv = inst_level[I_DRONE];
        int32_t root = DRONE_ROOTS[drone_step & 3u];
        idm_trk_tag(8, y, 2);
        ui_text(24, y, 1, "DRONE", set.sel == 2u ? K_INK : K_MID);
        for (k = 0; k < 3; k++) {        /* the chord: root, fifth, octave, breathing */
            int32_t bx = 8 + (root + 6 + (k == 1 ? 7 : k == 2 ? 12 : 0)) * 6, bh = 3 + (int32_t)(lv * 12.0f) + k * 2;
            cv_rect(bx, y + 28 - bh, 5, bh, K_PALEBLUE);
        }
        cv_rect(8, y + 29, 150, 1, K_FAINT);
        idm_trk_tag(8, y + 38, 3);
        ui_text(24, y + 38, 1, "GHOST", K_DIM);
        ui_text(8, y + 50, 1, "DESIGNED LATER", K_FAINT);
    }
}
#endif

static void idm_home_overview(void)
{
    char a[8], b[8], c[8], d[8];
    const char *names[4] = {"TEMPO", "SWING", "ROOT", "FILTER"}, *vals[4] = {a, b, c, d};
    const lane_t *s = cur_lane();
    idm_tracks_view();
    ui_brackets(168, 30, 64, 64, 6, K_CYAN_DIM);
    idm_sel_glyph(200, 62, 24.0f);
    idm_trk_tag(168, 100, set.sel);
    ui_text(184, 100, 1, lane_name(s), K_INK);
    ui_num(a, set.bpm, 3);
    ui_num(b, set.swing, 3);
    ui_num(c, idm_root(), 1);
    if (idm_root() > 0) {
        c[2] = 0;
        c[1] = c[0];
        c[0] = '+';
        ui_num(c + 1, idm_root(), 1);
    }
    ui_num(d, set.cutoff, 3);
    idm_kv(168, 118, 64, names, vals);
    ui_text(168, 172, 1, "MUTE", K_MID);
    {
        uint32_t t;
        for (t = 0; t < NTRACK; t++)     /* the mutes, as a row of cells */
            cv_rect(168 + 8 * (int32_t)t, 184, 6, 6, set.tmute[t] ? K_RED : lane_colour(&set.lane[trk_lane0(t)]));
    }
}

/* ---- HOME 2: the mixer, a bank of four tracks as dot faders ---- */
static void idm_home_mixer(void)
{
    uint32_t bank = set.sel / 4u, i, d;
    for (i = 0; i < 4u; i++) {
        uint32_t t = bank * 4u + i;
        int32_t x = 12 + 56 * (int32_t)i;
        const lane_t *s;
        uint16_t col;
        int lit, sel;
        char v[8];
        if (t >= NTRACK)
            break;
        s = &set.lane[trk_lane0(t)];
        col = trk_npad(t) > 1u ? K_VERMILION : lane_colour(s);
        lit = idm_knob_lit(i);
        sel = t == set.sel;
        if (sel)
            ui_brackets(x - 6, 26, 52, 170, 6, K_CYAN);
        idm_trk_tag(x, 32, t);
        ui_text(x, 44, 1, trk_npad(t) > 1u ? "KIT" : lane_name(s), K_MID);
        for (d = 0; d < 16u; d++) {      /* sixteen dots, lit to the level */
            int on = (int32_t)d * 8 < (int32_t)set.tlevel[t];
            int32_t y = 176 - 8 * (int32_t)d;
            ui_disc(x + 20, y, 3, on ? (set.tmute[t] ? K_DIM : col) : K_FAINT);
        }
        ui_num(v, set.tlevel[t], 3);
        ui_text_c(x + 20, 188, 1, v, lit ? K_AMBER : K_INK);
        if (set.tmute[t])
            ui_text_c(x + 20, 56, 1, "MUTE", K_RED);
        else if (trk_hits[t] && trk_pulse[t] > 0.3f)
            ui_disc(x + 20, 60, 3, K_INK);
    }
    ui_text(8, 204, 1, NTRACK > 4 ? (bank ? "BANK T5-T8" : "BANK T1-T4") : "TRACKS", K_MID);
    ui_text(8, 216, 1, "WHITE KEYS MUTE", K_DIM);
}

/* ---- HOME 3: randomness ---- */
static void idm_home_random(void)
{
    char a[8], d[8];
    const char *names[4] = {"DEPTH", "SCOPE", "AIM", "DRIFT"};
    const char *vals[4];
    uint32_t i;
    int32_t x, y;
    ui_num(a, set.rnd_depth, 3);
    ui_num(d, set.drift, 3);
    vals[0] = a;
    vals[1] = SCOPE_NAME[set.rnd_scope];
    vals[2] = TARGET_NAME[set.rnd_target];
    vals[3] = d;
    ui_brackets(8, 30, 150, 150, 8, K_CYAN_DIM);
    for (i = 0; i < 48u; i++) {          /* a field of dots, scattered as far as DEPTH goes */
        uint32_t h = (i * 2654435761u) ^ (idm_seed & 0xFFFFu) * (undo_ok ? 1u : 0u);
        float spread = (float)set.rnd_depth / 127.0f;
        ui_polar(83, 105, 8.0f + 60.0f * spread * (float)((h >> 8) & 255u) / 255.0f, (float)(h & 255u) / 255.0f, &x, &y);
        ui_disc(x, y, 1 + (int32_t)((h >> 16) & 1u), i % 5u ? K_DIM : K_INK);
    }
    ui_circle(83, 105, 8 + (int32_t)(60.0f * (float)set.drift / 127.0f), K_CYAN);
    idm_kv(160, 34, 74, names, vals);
    ui_text(160, 92, 1, "KEY  ROLL", K_INK);
    ui_text(160, 104, 1, "SEL  UNDO", undo_ok ? K_INK : K_DIM);
    ui_text(160, 128, 1, "AIM", K_DIM);
    if (set.rnd_target)
        ui_text(160, 140, 1, "EVERY TRACK", K_MID);
    else
        idm_trk_tag(160, 140, set.sel);
}

/* ---- EDIT 1: the sound page ---- */
#define LAT_Y0 26
#define LAT_Y1 150
static void idm_wobble_ring(int32_t cx, int32_t cy, float r, int32_t lobes, float amp, float ph, uint16_t c)
{
    int32_t i, x0 = 0, y0 = 0, x1, y1, seg = r < 30.0f ? 24 : 40;
    for (i = 0; i <= seg; i++) {
        float a = (float)i / (float)seg, rr = r + amp * fm_sin_turns(a * (float)lobes + ph);
        ui_polar(cx, cy, rr, a, &x1, &y1);
        if (i)
            cv_line(x0, y0, x1, y1, c);
        x0 = x1;
        y0 = y1;
    }
}

static void idm_metal_screen(const float *p, int32_t cy, float level, float ph)
{
    uint32_t i;
    int32_t lobes = 3 + (int32_t)(p[0] * 6.99f), off = (int32_t)(p[2] * 34.0f);
    float amp = (1.0f + 7.0f * p[1]) * (0.25f + 0.75f * level);
    float spacing = 6.0f + 28.0f / METAL_RATIO[(int32_t)(p[0] * 15.99f)];
    for (i = 1; i <= 9u; i++)
        idm_wobble_ring(120 - off, cy, 10.0f * (float)i, lobes, amp, ph, K_CYAN_DIM);
    for (i = 1; i <= 16u; i++) {
        float r = spacing * (float)i;
        if (r > 110.0f)
            break;
        idm_wobble_ring(120 + off, cy, r, lobes, amp * 0.6f, -ph, K_DIM);
    }
}

static void idm_pads_row(int32_t x, int32_t y)   /* a kit's eight sounds: their colours, the chosen one ringed */
{
    uint32_t r;
    for (r = 0; r < 8u; r++) {
        const lane_t *s = &set.lane[trk_lane0(set.sel) + r];
        int32_t px = x + 12 * (int32_t)r;
        ui_disc(px, y, 3, s->fill ? lane_colour(s) : K_DIM);
        if (r == set.pad[set.sel])
            ui_circle(px, y, 5, K_INK);
    }
}

static void idm_edit_sound(void)
{
    const lane_t *s = cur_lane();
    uint32_t i, now = plat_ms();
    int32_t cy = (LAT_Y0 + LAT_Y1) / 2;
    float p[4], level, ph = (float)(now % 4000u) / 4000.0f, fade_ms;
    char t[8];
    if (s->instr == I_NONE) {
        ui_text_c(120, 90, 2, "GHOST", K_DIM);
        ui_text_c(120, 112, 1, "DESIGNED LATER", K_FAINT);
        return;
    }
    idm_knobs(s, p);
    level = fm_minf(inst_level[s->instr], 1.5f);
    fade_ms = 160.0f * fm_exp2f(p[3] * 4.0f);
    ui_clip(LAT_Y0, LAT_Y1);
    if (s->instr == I_METAL)
        idm_metal_screen(p, cy, level, ph);
    else
        for (i = 1; i <= 7u; i++)
            idm_wobble_ring(120, cy, 14.0f * (float)i, 3 + (int32_t)s->instr, 1.0f + 5.0f * level,
                            ph * (i & 1u ? 1.0f : -1.0f), K_CYAN_DIM);
    for (i = 0; i < NWAVE; i++) {
        float age, life;
        if (!ui.wave_t[i])
            continue;
        age = (float)(now - ui.wave_t[i]);
        life = 1.0f - age / fade_ms;
        if (life <= 0.0f) {
            ui.wave_t[i] = 0;
            continue;
        }
        idm_wobble_ring(120, cy, 6.0f + age * 0.11f, 3 + (int32_t)(p[0] * 6.99f), 2.0f + 6.0f * p[1] * life, ph,
                        life > 0.5f ? INSTR[s->instr].colour : K_DIM);
    }
    idm_sel_glyph(120, cy, 40.0f);
    ui_clip_off();
    ui_brackets(4, LAT_Y0, 232, LAT_Y1 - LAT_Y0, 8, K_CYAN_DIM);
    idm_trk_tag(10, LAT_Y0 + 4, set.sel);
    if (trk_npad(set.sel) > 1u)
        idm_pads_row(146, LAT_Y0 + 8);
    cv_rect(8, 162, 224, 1, K_FAINT);
    for (i = 1; i < SCOPE_N; i++)
        cv_line(7 + (int32_t)i, 162 - scope[i - 1] / 6, 8 + (int32_t)i, 162 - scope[i] / 6, INSTR[s->instr].colour);
    for (i = 0; i < 4u; i++) {
        int32_t gx = 32 + 58 * (int32_t)i;
        int lit = idm_knob_lit(i);
        ui_gauge(gx, 196, 19, p[i], lit ? K_INK : INSTR[s->instr].colour, K_DIM);
        ui_num(t, s->knob[i], 3);
        ui_text_c(gx, 193, 1, t, lit ? K_AMBER : K_INK);
        ui_text_c(gx, 222, 1, INSTR[s->instr].knob[i], lit ? K_INK : K_MID);
    }
}

/* ---- EDIT 2: the sequence page: the lane as one large ring, its four numbers as gauges ---- */
static void idm_edit_seq(void)
{
    const lane_t *s = cur_lane();
    uint32_t i, li = cur_lane_i(), cur = (lane_pos[li] + s->len - 1u) % s->len;
    int32_t cx = 120, cy = 88, x, y;
    uint16_t col = lane_colour(s);
    char t[8];
    static const char *const NAME[4] = {"LENGTH", "FILL", "ROTATE", "RATE"};
    float v[4];
    ui_brackets(4, LAT_Y0, 232, LAT_Y1 - LAT_Y0, 8, K_CYAN_DIM);
    idm_trk_tag(10, LAT_Y0 + 4, set.sel);
    if (trk_npad(set.sel) > 1u)
        idm_pads_row(146, LAT_Y0 + 8);
    ui_circle(cx, cy, 52, K_CYAN_DIM);
    for (i = 0; i < s->len; i++) {       /* the steps around the ring: hits as discs, the playhead white */
        int hit = idm_hit_at(s, i), now = playing && i == cur;
        ui_polar(cx, cy, 52.0f, (float)i / (float)s->len, &x, &y);
        if (hit) {
            cv_line(cx, cy, x, y, K_FAINT);
            ui_disc(x, y, now ? 6 : 4, now ? K_INK : col);
        } else
            ui_disc(x, y, now ? 3 : 1, now ? K_INK : K_DIM);
    }
    ui_polar(cx, cy, 64.0f, 0.0f, &x, &y);   /* step one, marked outside */
    ui_text_c(x, y - 3, 1, "1", K_MID);
    idm_sel_glyph(cx, cy, 18.0f);
    v[0] = (float)s->len / (float)MAXLEN;
    v[1] = s->len ? (float)s->fill / (float)s->len : 0.0f;
    v[2] = s->len > 1u ? (float)s->rot / (float)(s->len - 1u) : 0.0f;
    v[3] = (float)s->rate / 3.0f;
    for (i = 0; i < 4u; i++) {
        int32_t gx = 32 + 58 * (int32_t)i;
        int lit = idm_knob_lit(i);
        ui_gauge(gx, 196, 19, v[i], lit ? K_INK : col, K_DIM);
        if (i == 3u)
            ui_text_c(gx, 193, 1, RATE_NAME[s->rate], lit ? K_AMBER : K_INK);
        else {
            ui_num(t, i == 0u ? s->len : i == 1u ? s->fill : s->rot, 2);
            ui_text_c(gx, 193, 1, t, lit ? K_AMBER : K_INK);
        }
        ui_text_c(gx, 222, 1, NAME[i], lit ? K_INK : K_MID);
    }
}

static void idm_splash(uint32_t t)
{
    float p[4], f = (float)t / (float)SPLASH_MS;
    uint32_t i;
    for (i = 0; i < 4u; i++)
        p[i] = f;
    ui_brackets(20, 20, 200, 200, 14, K_CYAN_DIM);
    for (i = 0; i < 4u; i++)
        INSTR[i].glyph(60 + 40 * (int32_t)i, 100, 16.0f, p, 0.0f, INSTR[i].colour, K_DIM);
    ui_text_c(120, 150, 3, "IDMACHINE", K_INK);
    ui_text_c(120, 180, 2, IDM_ROLE, K_CYAN);
    ui_text_c(120, 202, 1, IDM_VERSION, K_DIM);
}

static void idm_screen(void)
{
    if (ui.ctx == CTX_HOME) {
        idm_header("HOME", HOME_PAGE[ui.page[0]], K_INK, ui.page[0], NHOME);
        if (ui.page[0] == HP_OVERVIEW)
            idm_home_overview();
        else if (ui.page[0] == HP_MIXER)
            idm_home_mixer();
        else
            idm_home_random();
    } else {
        const lane_t *s = cur_lane();
        idm_header(lane_name(s), EDIT_PAGE[ui.page[1]], lane_colour(s), ui.page[1], NEDIT);
        if (ui.page[1] == EP_SOUND)
            idm_edit_sound();
        else
            idm_edit_seq();
    }
}

static void idm_draw(void)
{
    uint32_t now = plat_ms(), t = now - ui.boot;
    int32_t y;
    for (y = 0; y < 240; y += UI_BAND) {
        int32_t h = 240 - y < UI_BAND ? 240 - y : UI_BAND;
        ui_band(y, h);
        if (t < SPLASH_MS)
            idm_splash(t);
        else
            idm_screen();
        ui_band_end();
    }
}

void app_ui_init(void)
{
    touch_on(1);
    ui.boot = plat_ms();
    ui.knob_last = -1;
    ui.redraw = 1;
    idm_seed ^= plat_ms() * 2246822519u + 1u;
}

void app_frame(void)
{
    static uint32_t last_tick, last_draw, last_bar;
    uint32_t now = plat_ms(), i, hits = trk_hits[set.sel], tk = tick_n;
    int waves = 0, alive = 0;
    idm_input();
    if (hits != ui.hits_seen) {          /* the selected track hit: a wave */
        ui.hits_seen = hits;
        idm_wave();
    }
    if (playing && tk / 32u != last_bar) {   /* a bar: drift */
        last_bar = tk / 32u;
        idm_drift();
    }
    for (i = 0; i < NWAVE; i++)
        waves |= ui.wave_t[i] != 0u;
    for (i = 0; i < NTRACK; i++)
        alive |= trk_pulse[i] > 0.02f;
    alive |= inst_level[I_DRONE] > 0.001f;
    if (now - ui.boot < SPLASH_MS + 100u || tk != last_tick || alive || waves || (ui.msg_until && now >= ui.msg_until))
        ui.redraw = 1;
    if (ui.msg_until && now >= ui.msg_until)
        ui.msg_until = 0;
    last_tick = tk;
    if (ui.redraw && now - last_draw >= 33u) {   /* at most 30 frames a second */
        ui.redraw = 0;
        last_draw = now;
        idm_draw();
    }
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    const lane_t *s = cur_lane();
    if (!strcmp(what, "playing"))
        *got = playing;
    else if (!strcmp(what, "bpm"))
        *got = set.bpm;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else if (!strcmp(what, "ctx"))
        *got = ui.ctx;
    else if (!strcmp(what, "page"))
        *got = ui.page[ui.ctx];
    else if (!strcmp(what, "sel"))
        *got = set.sel;
    else if (!strcmp(what, "pad"))
        *got = set.pad[set.sel];
    else if (!strcmp(what, "instr"))
        *got = s->instr;
    else if (!strcmp(what, "len"))
        *got = s->len;
    else if (!strcmp(what, "fill"))
        *got = s->fill;
    else if (!strcmp(what, "rot"))
        *got = s->rot;
    else if (!strcmp(what, "rate"))
        *got = s->rate;
    else if (!strcmp(what, "swing"))
        *got = set.swing;
    else if (!strcmp(what, "mute0"))
        *got = set.tmute[0];
    else if (!strcmp(what, "level0"))
        *got = set.tlevel[0];
    else if (!strncmp(what, "knob", 4))
        *got = s->knob[atoi(what + 4) & 3];
    else
        return 0;
    return 1;
}
#endif
