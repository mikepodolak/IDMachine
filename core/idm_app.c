/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine: the app both roles share. A role's app.c defines IDM_PULSE or IDM_SCAPE and includes this.
 * Part of fm1-base's unity build, after the platform: gfx.c (cv_*), announce.c (ann_*) and lib/touch are in scope.
 *
 * Every track is an instrument (core/instr.c) with its own four knobs, length, Euclidean fill and rotation.
 *   SELECT        the track to edit (its glyph, knobs and ring or strip light up)
 *   K1..K4        that track's instrument's four knobs
 *   ALGO          its fill (hits in the length)          SEQ held: its rotation
 *   PRESET        its length (ring nodes or strip steps)  SEQ held: the tempo
 *   keys          play its instrument (DRONE: the root)
 *   EDIT / HOME   its instrument's page / the role's home
 *   PLAY, SAVE    the clock; keep everything */
#include "fastmath.h"
#include "ui.c"
#include "instr.c"

#if defined(IDM_PULSE)
#define IDM_ROLE "PULSE"
#define NTRACK 6
#define MAXLEN 32
#elif defined(IDM_SCAPE)
#define IDM_ROLE "SCAPE"
#define NTRACK 3
#define MAXLEN 16
#else
#error "a role's app.c defines IDM_PULSE or IDM_SCAPE"
#endif
#define IDM_VERSION "0.3 FOUR DRUMS"

/* ------------------------------------------------------------------ settings --- */
typedef struct {
    uint8_t instr, note, len, fill, rot;
    uint8_t knob[4];                     /* its instrument's knobs, 0..127 */
    uint8_t rsv[3];
} track_set_t;
typedef struct {
    uint32_t magic;
    track_set_t trk[NTRACK];
    uint8_t bpm, sel, rsv[2];
} settings_t;
#define SET_MAGIC (0x49444D33u + NTRACK)     /* "IDM3" + the role's track count */
static settings_t set;
static uint8_t set_dirty;

/* each role's tracks as they start: instrument, note, length, fill, rotation, knobs */
static const track_set_t TRACK_DEF[NTRACK] = {
#if defined(IDM_PULSE)
    {I_KICKS, 36, 16, 4, 0, {84, 74, 36, 40}, {0}},     /* T1 the kick */
    {I_NOISE, 64, 13, 3, 2, {100, 50, 30, 40}, {0}},    /* T2 claps: three bursts */
    {I_METAL, 62, 11, 5, 1, {92, 70, 20, 52}, {0}},     /* T3 bells and plates */
    {I_LASER, 70, 7, 3, 0, {80, 70, 90, 36}, {0}},      /* T4 zaps */
    {I_METAL, 79, 9, 2, 3, {116, 40, 70, 60}, {0}},     /* T5 glass */
    {I_NOISE, 96, 16, 9, 1, {0, 20, 70, 10}, {0}},      /* T6 hats */
#else
    {I_METAL, 43, 16, 5, 0, {40, 60, 40, 96}, {0}},     /* KIT 1 gongs, long */
    {I_METAL, 72, 12, 7, 2, {104, 96, 10, 30}, {0}},    /* KIT 2 bright clank */
    {I_DRONE, 38, 16, 2, 0, {60, 40, 50, 60}, {0}},     /* the drone: each hit moves the chord's root */
#endif
};

static void idm_settings_defaults(void)
{
    uint32_t t;
    set.magic = SET_MAGIC;
    for (t = 0; t < NTRACK; t++)
        set.trk[t] = TRACK_DEF[t];
    set.bpm = 132;
    set.sel = 0;
}

static int idm_settings_ok(void)
{
    uint32_t t, k;
    if (set.magic != SET_MAGIC || set.bpm < 60u || set.bpm > 200u || set.sel >= NTRACK)
        return 0;
    for (t = 0; t < NTRACK; t++) {
        const track_set_t *s = &set.trk[t];
        if (s->instr >= NINST || s->len < 1u || s->len > MAXLEN || s->fill > s->len || s->rot >= s->len)
            return 0;
        for (k = 0; k < 4u; k++)
            if (s->knob[k] > 127u)
                return 0;
    }
    return 1;
}

/* ---------------------------------------------------------------- the clock --- */
static int idm_hit_at(const track_set_t *t, uint32_t i)    /* Euclid: fill hits spread over len, rotated */
{
    return t->fill && ((i + t->rot) * t->fill) % t->len < t->fill;
}

static volatile uint8_t playing;
static volatile uint32_t step_n;        /* steps since PLAY */
static volatile uint32_t hit_mask;       /* tracks that hit on the latest step */
static float sample_acc;
static volatile float trk_pulse[NTRACK]; /* each track's last hit, falling: its glyph pulses */
static const int8_t DRONE_ROOTS[4] = {0, -2, 3, -5};   /* the drone's chord moves through these, a step per hit */
static uint32_t drone_step;

static void idm_knobs(const track_set_t *t, float *p)
{
    uint32_t i;
    for (i = 0; i < 4u; i++)
        p[i] = (float)t->knob[i] / 127.0f;
}

static void idm_clock_block(uint32_t n)  /* audio interrupt: whole steps that start in this block */
{
    float step_len = SR * 60.0f / ((float)set.bpm * 4.0f), p[4];
    uint32_t t, mask;
    for (t = 0; t < NTRACK; t++) {       /* the drone holds while the clock runs */
        if (set.trk[t].instr == I_DRONE) {
            idm_knobs(&set.trk[t], p);
            drone_set(playing ? 1.0f : drone.level_to, (float)set.trk[t].note + DRONE_ROOTS[drone_step & 3u], p);
        }
        trk_pulse[t] *= 0.93f;
    }
    if (!playing)
        return;
    sample_acc += (float)n;
    while (sample_acc >= step_len) {
        sample_acc -= step_len;
        mask = 0;
        for (t = 0; t < NTRACK; t++) {
            const track_set_t *s = &set.trk[t];
            if (!idm_hit_at(s, step_n % s->len))
                continue;
            mask |= 1u << t;
            trk_pulse[t] = 1.0f;
            if (s->instr == I_DRONE) {
                drone_step++;
                continue;
            }
            idm_knobs(s, p);
            INSTR[s->instr].hit(s->note, t == 0 ? 0.95f : 0.6f + 0.1f * (float)(step_n % 3u), p);
        }
        hit_mask = mask;
        step_n++;
    }
}

/* ------------------------------------------------------------------ the sound --- */
static float buf_l[APP_BLOCK], buf_r[APP_BLOCK];
static float gain_now;
#define SCOPE_N 224
static int8_t scope[SCOPE_N];            /* the latest block's output, for the instrument pages */

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t i;
    float gain = (float)master_q12 / 4096.0f * 8300000.0f;
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    idm_clock_block(n);
    for (i = 0; i < n; i++)
        buf_l[i] = buf_r[i] = 0.0f;
    instr_render(buf_l, buf_r, n);
    for (i = 0; i < n; i++) {
        float l = fm_tanhf(buf_l[i] * 1.6f), r = fm_tanhf(buf_r[i] * 1.6f);   /* a soft ceiling */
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

/* ------------------------------------------------------------------------ UI --- */
#define SPLASH_MS 1800u
enum { PAGE_HOME, PAGE_INSTR };
#define NWAVE 6
static struct {
    uint32_t keys, btn, boot;
    uint32_t knob_at;                    /* a knob turned: its readout lit for a moment */
    int32_t knob_last;
    char msg[2][20];
    uint32_t msg_until;
    uint32_t wave_t[NWAVE];              /* the instrument page: waves its hits sent out (when, 0 = none) */
    uint32_t wave_next;
    uint8_t page, redraw;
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

static void idm_say_track(void)          /* "T3 METAL", and its length */
{
    char t[20], n[8];
    const char *nm = INSTR[set.trk[set.sel].instr].name;
    uint32_t i = 3;
    t[0] = 'T';
    t[1] = (char)('1' + set.sel);
    t[2] = ' ';
    while (*nm && i < 18u)
        t[i++] = *nm++;
    t[i] = 0;
    ui_num(n, set.trk[set.sel].len, 2);
    app_say(t, n);
}

static void idm_input(void)
{
    uint32_t keys, btn = plat_buttons(), k;
    int32_t e;
    int seq = (int)(btn >> B_SEQ & 1u);
    track_set_t *s = &set.trk[set.sel];
    touch_poll();
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {        /* the keys play the selected track's instrument, a semitone a key */
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit)) {
            float p[4];
            int32_t note = (int32_t)s->note - 12 + (int32_t)k;
            idm_knobs(s, p);
            if (s->instr == I_DRONE) {   /* the drone: a key moves its root (and starts it, stopped) */
                s->note = (uint8_t)clamp(note, 24, 72);
                if (!playing)
                    drone_set(1.0f, (float)s->note, p);
            } else
                INSTR[s->instr].hit(note, 0.35f + 0.65f * (float)touch_vel(k) / 127.0f, p);
            trk_pulse[set.sel] = 1.0f;
            idm_wave();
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
        } else if (k == B_EDIT) {
            ui.page = PAGE_INSTR;
            ui.redraw = 1;
            if (ann_on())
                ann_say(INSTR[s->instr].name, 0, ANN_NOW);
        } else if (k == B_HOME) {
            ui.page = PAGE_HOME;
            ui.redraw = 1;
            if (ann_on())
                ann_say(IDM_ROLE, 0, ANN_NOW);
        }
    }
    if ((e = plat_enc(EN_SELECT)) != 0) {
        set.sel = (uint8_t)(((int32_t)set.sel + e % NTRACK + NTRACK) % NTRACK);
        ui.knob_last = -1;
        idm_say_track();
        s = &set.trk[set.sel];
    }
    for (k = EN_K1; k <= EN_K4; k++)
        if ((e = plat_enc((int)k)) != 0) {
            uint32_t i = k - EN_K1;
            s->knob[i] = (uint8_t)clamp((int32_t)s->knob[i] + e * 2, 0, 127);
            set_dirty = 1;
            ui.knob_at = plat_ms();
            ui.knob_last = (int32_t)i;
            ui.redraw = 1;
        }
    if ((e = plat_enc(EN_ALGO)) != 0) {
        char t[8];
        if (seq) {
            s->rot = (uint8_t)(((int32_t)s->rot + e % s->len + s->len) % s->len);
            ui_num(t, s->rot, 2);
            app_say("ROTATE", t);
        } else {
            s->fill = (uint8_t)clamp((int32_t)s->fill + e, 0, s->len);
            ui_num(t, s->fill, 2);
            app_say("FILL", t);
        }
        set_dirty = 1;
    }
    if ((e = plat_enc(EN_PRESET)) != 0) {
        char t[8];
        if (seq) {
            set.bpm = (uint8_t)clamp((int32_t)set.bpm + e, 60, 200);
            ui_num(t, set.bpm, 3);
            app_say("TEMPO", t);
        } else {
            s->len = (uint8_t)clamp((int32_t)s->len + e, 1, MAXLEN);
            if (s->fill > s->len)
                s->fill = s->len;
            if (s->rot >= s->len)
                s->rot = 0;
            ui_num(t, s->len, 2);
            app_say("LENGTH", t);
        }
        set_dirty = 1;
    }
    if (keys != ui.keys || btn != ui.btn)
        ui.redraw = 1;
    ui.keys = keys;
    ui.btn = btn;
    plat_glow(1);
    plat_leds(btn | (playing ? 1u << B_PLAY : 0u) | (set_dirty ? 1u << B_SAVE : 0u)
                  | (ui.page == PAGE_INSTR ? 1u << B_EDIT : 1u << B_HOME), keys);
}

void app_input_only(void) { idm_input(); }

/* ---- the screens ---- */
static void idm_header(const char *title, uint16_t tc)
{
    char t[8];
    ui_text(8, 7, 1, IDM_ROLE, K_CYAN);
    ui_text(44, 7, 1, title, tc);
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

static void idm_track_tag(int32_t x, int32_t y, uint32_t t)   /* "T3" in the track's instrument colour */
{
    char s[3] = {'T', (char)('1' + t), 0};
    ui_text(x, y, 1, s, INSTR[set.trk[t].instr].colour);
}

/* the selected track: its glyph, its instrument and knobs, its length, fill and rotation, as data */
static void idm_track_panel(int32_t x, int32_t y)
{
    const track_set_t *s = &set.trk[set.sel];
    const instr_t *in = &INSTR[s->instr];
    uint32_t i;
    float p[4], pu = trk_pulse[set.sel];
    char t[8];
    static const char *const SEQ_NAME[3] = {"LEN", "FILL", "ROT"};
    idm_knobs(s, p);
    ui_brackets(x, y, 64, 64, 6, K_CYAN_DIM);
    in->glyph(x + 32, y + 32, 26.0f, p, pu, pu > 0.3f ? K_INK : in->colour, K_DIM);
    idm_track_tag(x, y + 70, set.sel);
    ui_text(x + 16, y + 70, 1, in->name, K_INK);
    for (i = 0; i < 4u; i++) {
        int lit = idm_knob_lit(i);
        ui_text(x, y + 86 + 12 * (int32_t)i, 1, in->knob[i], lit ? K_INK : K_MID);
        ui_num(t, s->knob[i], 3);
        ui_text_r(x + 64, y + 86 + 12 * (int32_t)i, 1, t, lit ? K_AMBER : K_INK);
    }
    for (i = 0; i < 3u; i++) {
        ui_text(x, y + 140 + 12 * (int32_t)i, 1, SEQ_NAME[i], K_MID);
        ui_num(t, i == 0 ? s->len : i == 1 ? s->fill : s->rot, 2);
        ui_text_r(x + 64, y + 140 + 12 * (int32_t)i, 1, t, K_INK);
    }
}

#if defined(IDM_PULSE)
/* the HUD: a ring per track, outer T1 .. inner T6, each with its own node count; hits in the instrument's colour */
static void idm_home(void)
{
    static const int32_t R[NTRACK] = {74, 62, 50, 38, 27, 17};
    int32_t cx = 84, cy = 118, t, i;
    uint32_t sn = step_n, hm = hit_mask;
    idm_header("IDMACHINE", K_DIM);
    for (t = 0; t < NTRACK; t++) {
        const track_set_t *tr = &set.trk[t];
        uint16_t col = INSTR[tr->instr].colour;
        uint32_t cur = (sn + tr->len - 1u) % tr->len;     /* the step that sounded last */
        int sel = (uint32_t)t == set.sel;
        ui_circle(cx, cy, R[t], sel ? K_CYAN : K_CYAN_DIM);
        for (i = 0; i < tr->len; i++) {
            int32_t x, y, hit = idm_hit_at(tr, (uint32_t)i);
            int now = playing && (uint32_t)i == cur;
            ui_polar(cx, cy, (float)R[t], (float)i / (float)tr->len, &x, &y);
            if (now)
                ui_disc(x, y, hit ? 4 : 2, hit && (hm >> t & 1u) ? K_INK : K_MID);
            else if (hit)
                ui_disc(x, y, sel ? 3 : 2, col);
            else
                ui_dot(x, y, 2, sel ? K_CYAN : K_DIM);
        }
    }
    ui_brackets(6, 30, 156, 176, 8, K_CYAN_DIM);
    idm_track_tag(cx - 5, cy - 3, set.sel);
    idm_track_panel(168, 30);
    ui_text(8, 214, 1, "SEL TRACK  ALGO FILL  PRE LEN", K_DIM);
    ui_text(8, 226, 1, "SEQ+ALGO ROT  SEQ+PRE BPM  EDIT", K_DIM);
}
#else
/* SCAPE: the kits as step strips (as long as each track is), the drone as its moving chord, the ghost to come */
static void idm_home(void)
{
    int32_t t, i;
    uint32_t sn = step_n, hm = hit_mask;
    idm_header("IDMACHINE", K_DIM);
    for (t = 0; t < 4; t++) {
        int32_t y = 30 + t * 44;
        if (t < NTRACK) {
            const track_set_t *tr = &set.trk[t];
            uint16_t col = INSTR[tr->instr].colour;
            int sel = (uint32_t)t == set.sel;
            idm_track_tag(8, y, (uint32_t)t);
            ui_text(24, y, 1, INSTR[tr->instr].name, sel ? K_INK : K_MID);
            if (sel)
                cv_rect(8, y + 9, 150, 1, K_CYAN);
            if (tr->instr == I_DRONE) {  /* the chord: three bars at the root, fifth and octave, breathing */
                float lv = inst_level[I_DRONE];
                int32_t root = DRONE_ROOTS[drone_step & 3u], k;
                for (k = 0; k < 3; k++) {
                    int32_t bx = 8 + (root + 6 + (k == 1 ? 7 : k == 2 ? 12 : 0)) * 6;
                    int32_t bh = 4 + (int32_t)(lv * 14.0f) + k * 2;
                    cv_rect(bx, y + 30 - bh, 5, bh, col);
                }
                cv_rect(8, y + 31, 150, 1, K_FAINT);
            } else {
                uint32_t cur = (sn + tr->len - 1u) % tr->len;
                int32_t w = 150 / tr->len;
                for (i = 0; i < tr->len; i++) {
                    int hit = idm_hit_at(tr, (uint32_t)i), now = playing && (uint32_t)i == cur;
                    uint16_t c = now ? (hit && (hm >> t & 1u) ? K_INK : K_MID) : hit ? col : K_DIM;
                    cv_rect(8 + i * w, y + 14, w - 2, 16, c);
                    if (!hit && !now)
                        cv_rect(9 + i * w, y + 15, w - 4, 14, K_BG);
                }
            }
        } else {
            ui_text(8, y, 1, "GHOST", K_DIM);
            cv_rect(8, y + 22, 150, 1, K_FAINT);
            ui_text(8, y + 28, 1, "DESIGNED LATER", K_FAINT);
        }
    }
    idm_track_panel(168, 30);
    ui_text(8, 214, 1, "SEL TRACK  ALGO FILL  PRE LEN", K_DIM);
    ui_text(8, 226, 1, "SEQ+ALGO ROT  SEQ+PRE BPM  EDIT", K_DIM);
}
#endif

/* ---- the instrument pages ---- */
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

/* METAL's screen: two operators as an interference lattice (BEND parts the centres, RATIO spaces the modulator's
 * rings, INDEX ripples them with the level) */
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

static void idm_instr_page(void)
{
    const track_set_t *s = &set.trk[set.sel];
    const instr_t *in = &INSTR[s->instr];
    uint32_t i, now = plat_ms();
    int32_t cy = (LAT_Y0 + LAT_Y1) / 2;
    float p[4], level = fm_minf(inst_level[s->instr], 1.5f), ph = (float)(now % 4000u) / 4000.0f, fade_ms, pu;
    char t[8];
    idm_knobs(s, p);
    fade_ms = 160.0f * fm_exp2f(p[3] * 4.0f);
    pu = trk_pulse[set.sel];
    idm_header(in->name, in->colour);
    ui_clip(LAT_Y0, LAT_Y1);
    if (s->instr == I_METAL)
        idm_metal_screen(p, cy, level, ph);
    else                                 /* the others, for now: rings rippling with the level */
        for (i = 1; i <= 7u; i++)
            idm_wobble_ring(120, cy, 14.0f * (float)i, 3 + (int32_t)s->instr, 1.0f + 5.0f * level,
                            ph * (i & 1u ? 1.0f : -1.0f), K_CYAN_DIM);
    for (i = 0; i < NWAVE; i++) {        /* the hits' waves, in the instrument's colour */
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
                        life > 0.5f ? in->colour : K_DIM);
    }
    in->glyph(120, cy, 40.0f, p, pu, pu > 0.3f ? K_INK : in->colour, K_DIM);
    ui_clip_off();
    ui_brackets(4, LAT_Y0, 232, LAT_Y1 - LAT_Y0, 8, K_CYAN_DIM);
    idm_track_tag(10, LAT_Y0 + 4, set.sel);
    cv_rect(8, 162, 224, 1, K_FAINT);
    for (i = 1; i < SCOPE_N; i++)        /* the scope: everything playing now */
        cv_line(7 + (int32_t)i, 162 - scope[i - 1] / 6, 8 + (int32_t)i, 162 - scope[i] / 6, in->colour);
    for (i = 0; i < 4u; i++) {           /* the gauges */
        int32_t gx = 32 + 58 * (int32_t)i;
        int lit = idm_knob_lit(i);
        ui_gauge(gx, 196, 19, p[i], lit ? K_INK : in->colour, K_DIM);
        ui_num(t, s->knob[i], 3);
        ui_text_c(gx, 193, 1, t, lit ? K_AMBER : K_INK);
        ui_text_c(gx, 222, 1, in->knob[i], lit ? K_INK : K_MID);
    }
}

static void idm_splash(uint32_t t)       /* the name, the role, the instruments' signs in a row */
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

static void idm_draw(void)
{
    uint32_t now = plat_ms(), t = now - ui.boot;
    int32_t y;
    for (y = 0; y < 240; y += UI_BAND) {
        int32_t h = 240 - y < UI_BAND ? 240 - y : UI_BAND;
        ui_band(y, h);
        if (t < SPLASH_MS)
            idm_splash(t);
        else if (ui.page == PAGE_INSTR)
            idm_instr_page();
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
    uint32_t now = plat_ms(), i;
    int waves = 0, alive = 0;
    idm_input();
    if (step_n != last_step && (hit_mask >> set.sel & 1u))   /* the selected track hit: a wave */
        idm_wave();
    for (i = 0; i < NWAVE; i++)
        waves |= ui.wave_t[i] != 0u;
    for (i = 0; i < NTRACK; i++)
        alive |= trk_pulse[i] > 0.02f;
    alive |= inst_level[I_DRONE] > 0.001f;
    if (now - ui.boot < SPLASH_MS + 100u || step_n != last_step || alive || (ui.msg_until && now >= ui.msg_until)
        || (ui.page == PAGE_INSTR && (waves || inst_level[set.trk[set.sel].instr] > 0.002f)))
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
    else if (!strcmp(what, "sel"))
        *got = set.sel;
    else if (!strcmp(what, "len"))
        *got = set.trk[set.sel].len;
    else if (!strcmp(what, "fill"))
        *got = set.trk[set.sel].fill;
    else if (!strcmp(what, "rot"))
        *got = set.trk[set.sel].rot;
    else if (!strncmp(what, "knob", 4))
        *got = set.trk[set.sel].knob[atoi(what + 4) & 3];
    else
        return 0;
    return 1;
}
#endif
