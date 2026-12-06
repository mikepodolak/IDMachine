/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine: the app both roles share. A role's app.c defines IDM_PULSE or IDM_SCAPE and includes this.
 * Part of fm1-base's unity build, after the platform: gfx.c (cv_*), announce.c (ann_*) and lib/touch are in scope.
 *
 * What each control does in this build:
 *   keys      METAL at the key's pitch (velocity from the keys)
 *   K1..K4    METAL's RATIO INDEX BEND DECAY (its glyph and its screen follow)
 *   EDIT      METAL's own page; HOME back to the role's home
 *   ALGO      tempo, 60 .. 200 BPM
 *   PLAY      the clock: PULSE's six Euclid tracks / SCAPE's two kits play METAL, each track its own variation
 *   SAVE      keep the settings */
#include "fastmath.h"
#include "ui.c"
#include "glyph.c"
#include "metal.c"

#if defined(IDM_PULSE)
#define IDM_ROLE "PULSE"
#elif defined(IDM_SCAPE)
#define IDM_ROLE "SCAPE"
#else
#error "a role's app.c defines IDM_PULSE or IDM_SCAPE"
#endif
#define IDM_VERSION "0.2 METAL"

/* ------------------------------------------------------------------ settings --- */
#define SET_MAGIC 0x49444D31u            /* "IDM1" */
typedef struct {
    uint32_t magic;
    uint8_t knob[4];                     /* METAL: RATIO INDEX BEND DECAY, 0..127 */
    uint8_t bpm;
    uint8_t rsv[3];
} settings_t;
static settings_t set;
static uint8_t set_dirty;

static void idm_settings_defaults(void)
{
    set.magic = SET_MAGIC;
    set.knob[0] = 72;
    set.knob[1] = 96;
    set.knob[2] = 20;
    set.knob[3] = 40;
    set.bpm = 136;
}

static const char *const KNOB_NAME[4] = {"RATIO", "INDEX", "BEND", "DECAY"};

/* ---------------------------------------------------------------- the patterns --- */
/* PULSE: six tracks, each its own length (polymeter), Euclidean fill, note and variation of METAL (offsets to the
 * four knobs, in knob steps: the shape a track's parameter locks will take); SCAPE: two kits of 16 steps */
typedef struct {
    uint8_t len, fill, rot;
    int8_t note;
    int8_t off[4];
} track_t;
#if defined(IDM_PULSE)
#define NTRACK 6
static const track_t TRACK[NTRACK] = {
    {16, 5, 0, 36, {-40, -30, 30, -8}},  /* T1 a low struck plate, the downbeat */
    {13, 3, 2, 50, {0, 10, 0, -10}},     /* T2 plates */
    {11, 7, 1, 62, {20, -10, -10, 20}},  /* T3 bell pings */
    {7, 4, 0, 69, {30, 30, 20, -25}},    /* T4 clank */
    {9, 2, 3, 76, {45, -20, 40, 10}},    /* T5 glass */
    {16, 9, 1, 86, {55, 40, 0, -45}},    /* T6 ticks, nearly hats */
};
#else
#define NTRACK 2
static const track_t TRACK[NTRACK] = {
    {16, 6, 0, 38, {-30, -10, 20, -5}},  /* KIT 1 low metal */
    {16, 11, 3, 67, {40, 30, 0, -35}},   /* KIT 2 bright clank */
};
#endif

static int idm_euclid(const track_t *t, uint32_t i) { return ((i + t->rot) * t->fill) % t->len < t->fill; }

/* the clock: the render counts samples; the screen reads where every track is */
static volatile uint8_t playing;
static volatile uint32_t step_n;        /* steps since PLAY */
static volatile uint32_t hit_mask;       /* tracks that hit on the latest step */
static float sample_acc;

/* ------------------------------------------------------------------ the sound --- */
static float knobf[4];                   /* set.knob as 0..1 */
static volatile float pulse;             /* the glyph's pulse: the last hit, falling */
static float buf_l[APP_BLOCK], buf_r[APP_BLOCK];
static float gain_now;
#define SCOPE_N 224
static int8_t scope[SCOPE_N];            /* the latest block's output, for METAL's screen */

static void idm_knobs_to_float(void)
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        knobf[i] = (float)set.knob[i] / 127.0f;
}

static void idm_track_knobs(const track_t *t, float *p)   /* the knobs plus the track's variation, 0..1 */
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        p[i] = (float)clamp((int32_t)set.knob[i] + t->off[i], 0, 127) / 127.0f;
}

static void idm_clock_block(uint32_t n)  /* audio interrupt: whole steps that start in this block */
{
    float step_len = 44100.0f * 60.0f / ((float)set.bpm * 4.0f), p[4];
    uint32_t t, mask;
    if (!playing)
        return;
    sample_acc += (float)n;
    while (sample_acc >= step_len) {
        sample_acc -= step_len;
        mask = 0;
        for (t = 0; t < NTRACK; t++)
            if (idm_euclid(&TRACK[t], step_n % TRACK[t].len)) {
                mask |= 1u << t;
                idm_track_knobs(&TRACK[t], p);
                metal_hit(TRACK[t].note, t == 0 ? 0.95f : 0.55f + 0.08f * (float)(step_n % 3u), p);
            }
        hit_mask = mask;
        if (mask)
            pulse = 1.0f;
        step_n++;
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i;
    float gain = (float)master_q12 / 4096.0f * 8300000.0f;
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    idm_clock_block(n);
    for (i = 0; i < n; i++)
        buf_l[i] = buf_r[i] = 0.0f;
    metal_render(buf_l, buf_r, n);
    for (i = 0; i < n; i++) {
        float l = fm_tanhf(buf_l[i] * 1.8f), r = fm_tanhf(buf_r[i] * 1.8f);   /* a soft ceiling */
        if (i < SCOPE_N)
            scope[i] = (int8_t)((l + r) * 60.0f);
        gain_now += (gain - gain_now) * 0.004f;
        lr[2 * i] = (int32_t)(l * gain_now);
        lr[2 * i + 1] = (int32_t)(r * gain_now);
    }
    pulse *= 0.93f;                      /* ~80 ms at 172 blocks a second */
}

void app_panic(void)
{
    uint32_t i;
    playing = 0;
    for (i = 0; i < METAL_VOICES; i++)
        metal_v[i].on = 0;
}

void app_init(void)
{
    if (plat_store_load(OBJ_SETTINGS, &set, sizeof set) != (int)sizeof set || set.magic != SET_MAGIC || set.bpm < 60u
        || set.bpm > 200u || set.knob[0] > 127u || set.knob[1] > 127u || set.knob[2] > 127u || set.knob[3] > 127u)
        idm_settings_defaults();
    idm_knobs_to_float();
}

/* ------------------------------------------------------------------------ UI --- */
#define SPLASH_MS 1800u
enum { PAGE_HOME, PAGE_METAL };
#define NWAVE 6
static struct {
    uint32_t keys, btn, boot;
    uint32_t knob_at;                    /* a knob turned: its readout lit for a moment */
    int32_t knob_last;
    char msg[2][20];
    uint32_t msg_until;
    uint32_t hits_seen;                  /* metal_hits at the last frame: each new one sends a wave out */
    uint32_t wave_t[NWAVE];              /* METAL's screen: the waves the hits sent out (when, 0 = none) */
    float wave_v[NWAVE];
    uint32_t wave_next;
    uint8_t page, splash_done, redraw;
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

static void idm_input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    touch_poll();
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {        /* key 0 is F3: METAL two octaves down from there, to the top */
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit)) {
            metal_hit(29 + (int32_t)k * 2, 0.35f + 0.65f * (float)touch_vel(k) / 127.0f, knobf);
            pulse = 1.0f;
        }
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (k == B_PLAY) {
            if (!playing) {
                sample_acc = 1e9f;       /* the first step at once */
                step_n = 0;
            }
            playing = (uint8_t)!playing;
            app_say(playing ? "PLAY" : "STOP", "");
        } else if (k == B_SAVE) {
            if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
                set_dirty = 0;
                app_say("SAVED", "");
            } else
                app_say("SAVE", "FAILED");
        } else if (k == B_EDIT) {
            ui.page = PAGE_METAL;
            ui.redraw = 1;
            if (ann_on())
                ann_say("METAL", 0, ANN_NOW);
        } else if (k == B_HOME) {
            ui.page = PAGE_HOME;
            ui.redraw = 1;
            if (ann_on())
                ann_say(IDM_ROLE, 0, ANN_NOW);
        }
    }
    for (k = EN_K1; k <= EN_K4; k++)
        if ((e = plat_enc((int)k)) != 0) {
            uint32_t i = k - EN_K1;
            set.knob[i] = (uint8_t)clamp((int32_t)set.knob[i] + e * 2, 0, 127);
            idm_knobs_to_float();
            set_dirty = 1;
            ui.knob_at = plat_ms();
            ui.knob_last = (int32_t)i;
            ui.redraw = 1;
        }
    if ((e = plat_enc(EN_ALGO)) != 0) {
        char t[8];
        set.bpm = (uint8_t)clamp((int32_t)set.bpm + e, 60, 200);
        set_dirty = 1;
        ui_num(t, set.bpm, 3);
        app_say("TEMPO", t);
    }
    (void)plat_enc(EN_SELECT);
    (void)plat_enc(EN_PRESET);
    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1;
    ui.keys = keys;
    ui.btn = btn;
    plat_glow(1);
    plat_leds(btn | (playing ? 1u << B_PLAY : 0u) | (set_dirty ? 1u << B_SAVE : 0u)
                  | (ui.page == PAGE_METAL ? 1u << B_EDIT : 1u << B_HOME), keys);
}

void app_input_only(void) { idm_input(); }

/* ---- the screens ---- */
static void idm_header(const char *title)
{
    char t[8];
    ui_text(8, 7, 1, IDM_ROLE, K_CYAN);
    ui_text(44, 7, 1, title, K_DIM);
    ui_num(t, set.bpm, 3);
    ui_text_r(232, 7, 1, t, playing ? K_AMBER : K_MID);
    ui_text_r(212, 7, 1, playing ? ">" : "*", playing ? K_AMBER : K_DIM);
    cv_rect(8, 19, 224, 1, K_FAINT);
    if (plat_ms() < ui.msg_until) {      /* a message over the header for a moment */
        cv_rect(0, 0, 240, 19, K_BG);
        ui_text(8, 7, 1, ui.msg[0], K_INK);
        ui_text(8 + ui_text_w(ui.msg[0], 1) + 8, 7, 1, ui.msg[1], K_AMBER);
    }
}

static int idm_knob_lit(uint32_t i) { return (int32_t)i == ui.knob_last && plat_ms() - ui.knob_at < 600u; }

static void idm_glyph_panel(int32_t x, int32_t y)   /* METAL's sign and its knobs, as data */
{
    uint32_t i;
    char t[8];
    ui_brackets(x, y, 64, 64, 6, K_CYAN_DIM);
    glyph_metal(x + 32, y + 32, 19.0f, knobf, pulse, pulse > 0.3f ? K_AMBER : K_INK, K_DIM);
    ui_text(x, y + 70, 1, "METAL", K_INK);
    for (i = 0; i < 4u; i++) {
        int lit = idm_knob_lit(i);
        ui_text(x, y + 86 + 12 * (int32_t)i, 1, KNOB_NAME[i], lit ? K_INK : K_MID);
        ui_num(t, set.knob[i], 3);
        ui_text_r(x + 64, y + 86 + 12 * (int32_t)i, 1, t, lit ? K_AMBER : K_INK);
    }
}

#if defined(IDM_PULSE)
/* the HUD: a ring per track, outer T1 .. inner T6; each turns at its own length */
static void idm_home(void)
{
    static const int32_t R[NTRACK] = {74, 62, 50, 38, 27, 17};
    int32_t cx = 84, cy = 118, t, i;
    uint32_t sn = step_n, hm = hit_mask;
    idm_header("IDMACHINE");
    for (t = 0; t < NTRACK; t++) {
        const track_t *tr = &TRACK[t];
        uint32_t cur = (sn + tr->len - 1u) % tr->len;     /* the step that sounded last */
        ui_circle(cx, cy, R[t], K_CYAN_DIM);
        for (i = 0; i < tr->len; i++) {
            int32_t x, y, hit = idm_euclid(tr, (uint32_t)i);
            int now = playing && (uint32_t)i == cur;
            ui_polar(cx, cy, (float)R[t], (float)i / (float)tr->len, &x, &y);
            if (now)                     /* the playhead: amber, large on a hit */
                ui_dot(x, y, hit ? 7 : 4, hit && (hm >> t & 1u) ? K_AMBER : K_MID);
            else
                ui_dot(x, y, hit ? 4 : 2, hit ? K_INK : K_CYAN);
        }
    }
    ui_brackets(6, 30, 156, 176, 8, K_CYAN);
    ui_text_c(cx, cy - 3, 1, "W01", K_AMBER);
    idm_glyph_panel(168, 30);
    ui_text(8, 214, 1, "POLY 16:13:11:7:9:16", K_MID);
    ui_text(8, 226, 1, "PLAY RUN  EDIT METAL  ALGO BPM", K_DIM);
}
#else
/* two kits as grids, the drone and the ghost melody as lanes still to come */
static void idm_home(void)
{
    int32_t t, i;
    uint32_t sn = step_n, cur = (sn + 15u) % 16u, hm = hit_mask;
    static const char *const LANE[4] = {"KIT 1", "KIT 2", "DRONE", "GHOST"};
    idm_header("IDMACHINE");
    for (t = 0; t < 4; t++) {
        int32_t y = 38 + t * 40;
        ui_text(8, y, 1, LANE[t], t < 2 ? K_INK : K_DIM);
        if (t < 2) {
            for (i = 0; i < 16; i++) {
                int hit = idm_euclid(&TRACK[t], (uint32_t)i), now = playing && (uint32_t)i == cur;
                uint16_t c = now ? (hit && (hm >> t & 1u) ? K_AMBER : K_INK) : hit ? K_INK : K_DIM;
                cv_rect(8 + i * 9, y + 12, 7, 14, now && !hit ? K_MID : c);
                if (!hit && !now)
                    cv_rect(9 + i * 9, y + 13, 5, 12, K_BG);
            }
        } else {
            cv_rect(8, y + 18, 143, 1, K_FAINT);
            ui_text(8, y + 24, 1, "DESIGNED LATER", K_FAINT);
        }
    }
    idm_glyph_panel(168, 30);
    ui_text(8, 214, 1, "KITS 16:16", K_MID);
    ui_text(8, 226, 1, "PLAY RUN  EDIT METAL  ALGO BPM", K_DIM);
}
#endif

/* METAL's own page. The screen is two operators drawing an interference lattice: the carrier's rings around one
 * centre, the modulator's around another; BEND pulls the centres apart, RATIO sets the modulator's ring spacing,
 * INDEX makes every ring ripple (as many lobes as the glyph has arms), and the ripple grows with the sound's level.
 * Each hit sends a wave out (amber, fading as DECAY says). Under it the output's scope, then the four gauges. */
#define LAT_Y0 26
#define LAT_Y1 150
static void idm_lattice_ring(int32_t cx, int32_t cy, float r, int32_t lobes, float amp, float ph, uint16_t c)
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

static void idm_metal_page(void)
{
    uint32_t i, now = plat_ms();
    int32_t lobes = 3 + (int32_t)(knobf[0] * 6.99f), cy = (LAT_Y0 + LAT_Y1) / 2, off = (int32_t)(knobf[2] * 34.0f);
    float level = fm_minf(metal_level, 1.5f), amp = (1.0f + 7.0f * knobf[1]) * (0.25f + 0.75f * level);
    float spacing_m = 6.0f + 28.0f / METAL_RATIO[(int32_t)(knobf[0] * 15.99f)], ph = (float)(now % 4000u) / 4000.0f;
    float fade_ms = 120.0f * fm_exp2f(knobf[3] * 4.5f);
    char t[8];
    idm_header("METAL");
    ui_clip(LAT_Y0, LAT_Y1);
    for (i = 1; i <= 9u; i++)            /* the carrier's rings */
        idm_lattice_ring(120 - off, cy, 10.0f * (float)i, lobes, amp, ph, K_CYAN_DIM);
    for (i = 1; i <= 16u; i++) {         /* the modulator's */
        float r = spacing_m * (float)i;
        if (r > 110.0f)
            break;
        idm_lattice_ring(120 + off, cy, r, lobes, amp * 0.6f, -ph, K_DIM);
    }
    for (i = 0; i < NWAVE; i++) {        /* the hits' waves */
        float age, life;
        if (!ui.wave_t[i])
            continue;
        age = (float)(now - ui.wave_t[i]);
        life = 1.0f - age / fade_ms;
        if (life <= 0.0f) {
            ui.wave_t[i] = 0;
            continue;
        }
        idm_lattice_ring(120, cy, 4.0f + age * 0.11f, lobes, amp * 1.5f, ph,
                         life > 0.5f && ui.wave_v[i] > 0.6f ? K_AMBER : K_MID);
    }
    glyph_metal(120, cy, 15.0f, knobf, pulse, pulse > 0.3f ? K_AMBER : K_INK, K_BG);
    ui_clip_off();
    ui_brackets(4, LAT_Y0, 232, LAT_Y1 - LAT_Y0, 8, K_CYAN);
    cv_rect(8, 162, 224, 1, K_FAINT);
    for (i = 1; i < SCOPE_N; i++)        /* the scope: what METAL is playing now */
        cv_line(7 + (int32_t)i, 162 - scope[i - 1] / 6, 8 + (int32_t)i, 162 - scope[i] / 6, K_CYAN);
    for (i = 0; i < 4u; i++) {           /* the gauges */
        int32_t gx = 32 + 58 * (int32_t)i;
        int lit = idm_knob_lit(i);
        ui_gauge(gx, 196, 19, knobf[i], lit ? K_AMBER : K_INK, K_DIM);
        ui_num(t, set.knob[i], 3);
        ui_text_c(gx, 193, 1, t, lit ? K_AMBER : K_INK);
        ui_text_c(gx, 222, 1, KNOB_NAME[i], lit ? K_INK : K_MID);
    }
}

static void idm_splash(uint32_t t)       /* the name, the role, METAL's sign unfolding */
{
    float p[4], f = (float)t / (float)SPLASH_MS;
    p[0] = f;
    p[1] = f;
    p[2] = 1.0f - f;
    p[3] = f;
    ui_brackets(20, 20, 200, 200, 14, K_CYAN_DIM);
    glyph_metal(120, 96, 40.0f + 20.0f * f, p, 0.0f, K_INK, K_DIM);
    ui_text_c(120, 160, 3, "IDMACHINE", K_INK);
    ui_text_c(120, 190, 2, IDM_ROLE, K_CYAN);
    ui_text_c(120, 210, 1, IDM_VERSION, K_DIM);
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
        else if (ui.page == PAGE_METAL)
            idm_metal_page();
        else
            idm_home();
        ui_band_end();
    }
}

void app_ui_init(void)
{
    touch_on(1);
    ui.boot = plat_ms();
    ui.knob_last = -1;
    ui.redraw = 1;
}

void app_frame(void)
{
    static uint32_t last_step, last_draw;
    uint32_t now = plat_ms(), hits = metal_hits, i;
    int waves = 0;
    idm_input();
    if (hits != ui.hits_seen) {          /* new hits: a wave (the newest few are kept) */
        ui.hits_seen = hits;
        ui.wave_t[ui.wave_next] = now ? now : 1u;
        ui.wave_v[ui.wave_next] = pulse;
        ui.wave_next = (ui.wave_next + 1u) % NWAVE;
    }
    for (i = 0; i < NWAVE; i++)
        waves |= ui.wave_t[i] != 0u;
    if (now - ui.boot < SPLASH_MS + 100u || step_n != last_step || pulse > 0.02f || (ui.msg_until && now >= ui.msg_until)
        || (ui.page == PAGE_METAL && (waves || metal_level > 0.002f)))
        ui.redraw = 1;
    if (ui.msg_until && now >= ui.msg_until)
        ui.msg_until = 0;
    last_step = step_n;
    if (ui.redraw && now - last_draw >= 33u) {   /* at most 30 frames a second */
        ui.redraw = 0;
        last_draw = now;
        idm_draw();
    }
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "playing"))
        *got = playing;
    else if (!strcmp(what, "bpm"))
        *got = set.bpm;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else if (!strcmp(what, "page"))
        *got = ui.page;
    else if (!strncmp(what, "knob", 4))
        *got = set.knob[atoi(what + 4) & 3];
    else
        return 0;
    return 1;
}
#endif
