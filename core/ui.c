/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine's drawing kit: the palette, IDM-5 type, circles and HUD marks, and the banded screen (the whole
 * 240 x 240 drawn through a canvas of 240 x BAND rows, one band at a time). Part of the unity build, after
 * fm1-base's gfx.c: cv_* are in scope. Draw in screen coordinates; ui_band() clips to the band being drawn. */
#include "type5x7.h"

/* the palette (screen-print colours on a deep navy ground): grey data type; structure in a muted blue; each
 * instrument owns one flat colour (core/instr.c); white for what is touched; red only for record and warnings.
 * (K_CYAN / K_AMBER keep their old names: the structure colour and the "now" colour.) */
#define K_BG RGB(12, 16, 30)
#define K_INK RGB(236, 232, 222)
#define K_MID RGB(128, 138, 158)
#define K_DIM RGB(56, 66, 94)
#define K_FAINT RGB(28, 36, 58)
#define K_CYAN RGB(110, 150, 205)
#define K_CYAN_DIM RGB(38, 54, 88)
#define K_AMBER RGB(236, 178, 52)
#define K_RED RGB(238, 72, 44)
/* the eight neons (holographic, after WAVEFORM OPTICS), around the colour wheel. The old names stay: */
#define K_VERMILION RGB(255, 74, 60)     /* neon red-orange */
#define K_TAN RGB(255, 190, 32)          /* amber */
#define K_CREAM RGB(184, 255, 60)        /* acid lime */
#define K_COBALT RGB(60, 244, 176)       /* mint */
#define K_PALEBLUE RGB(0, 214, 255)      /* cyan */
#define K_MUSTARD RGB(112, 96, 255)      /* electric violet */
#define K_PINK RGB(232, 48, 224)         /* magenta */
#define K_GREEN RGB(255, 96, 168)        /* hot pink */
/* the eight track colours, shared by both firmwares: a track owns its colour, a family its form */
static const uint16_t TRACK_COLOUR[8] = {K_VERMILION, K_TAN, K_CREAM, K_COBALT, K_PALEBLUE, K_MUSTARD, K_PINK, K_GREEN};

#define UI_BAND 96                       /* canvas rows: app.h APP_CANVAS_PX is 240 x UI_BAND */
#define UI_TAU 6.2831853f

static int32_t ui_band_y, ui_band_h;     /* the band being drawn: screen rows ui_band_y .. +ui_band_h-1 */

/* begin the band at screen row y (clear it to the ground); draw the whole scene, every band clips it */
static void ui_band(int32_t y, int32_t h)
{
    cv_begin(240, (uint32_t)h, K_BG);
    cv_oy = -y;                          /* screen row y lands on canvas row 0 */
    cv_y0 = 0;
    cv_y1 = h;
    ui_band_y = y;
    ui_band_h = h;
}

/* drawing kept to screen rows y0 .. y1-1 (within the band), until ui_clip_off */
static void ui_clip(int32_t y0, int32_t y1)
{
    cv_y0 = clamp(y0 - ui_band_y, 0, ui_band_h);
    cv_y1 = clamp(y1 - ui_band_y, 0, ui_band_h);
}
static void ui_clip_off(void)
{
    cv_y0 = 0;
    cv_y1 = ui_band_h;
}
static void ui_band_end(void) { cv_blit(0, (uint32_t)ui_band_y); }

/* IDM-5: a glyph 5 x 7 at scale s (each dot s x s), advance 6 s; returns the pen after the text. ui_text draws
 * lower case as capitals (the screens' voice); ui_textm keeps it (the title) */
static int32_t ui_text_any(int32_t x, int32_t y, int32_t s, const char *t, uint16_t c, int caps)
{
    for (; *t; t++, x += 6 * s) {
        uint32_t ch = (uint8_t)*t, col, row;
        if (caps && ch >= 'a' && ch <= 'z')
            ch -= 32u;
        if (ch < TYPE_FIRST || ch > TYPE_LAST)
            ch = '?';
        for (col = 0; col < 5u; col++) {
            uint32_t bits = TYPE5X7[ch - TYPE_FIRST][col];
            for (row = 0; row < 7u; row++)
                if (bits >> row & 1u) {
                    if (s == 1)
                        cv_pset(x + (int32_t)col, y + (int32_t)row, c);
                    else
                        cv_rect(x + (int32_t)col * s, y + (int32_t)row * s, s, s, c);
                }
        }
    }
    return x;
}
static int32_t ui_text(int32_t x, int32_t y, int32_t s, const char *t, uint16_t c) { return ui_text_any(x, y, s, t, c, 1); }
static int32_t ui_textm(int32_t x, int32_t y, int32_t s, const char *t, uint16_t c) { return ui_text_any(x, y, s, t, c, 0); }
static int32_t ui_text_w(const char *t, int32_t s)
{
    int32_t n = 0;
    while (t[n])
        n++;
    return n ? n * 6 * s - s : 0;
}
static void ui_text_r(int32_t x, int32_t y, int32_t s, const char *t, uint16_t c) { ui_text(x - ui_text_w(t, s), y, s, t, c); }
static void ui_text_c(int32_t x, int32_t y, int32_t s, const char *t, uint16_t c) { ui_text(x - ui_text_w(t, s) / 2, y, s, t, c); }

/* the title, IDMachine_ROLE: IDM bright, achine quiet, _ROLE in cyan; x the left edge, or the centre if centre */
static void ui_title(int32_t x, int32_t y, int32_t s, const char *role, int centre)
{
    int32_t n = 0;
    while (role[n])
        n++;
    if (centre)
        x -= ((10 + n) * 6 * s - s) / 2;
    x = ui_textm(x, y, s, "IDM", K_INK);
    x = ui_textm(x, y, s, "achine", K_MID);
    x = ui_textm(x, y, s, "_", K_CYAN);
    ui_text(x, y, s, role, K_CYAN);
}

/* v as digits, zero-padded to w (DEC 038: columns never jump) */
static void ui_num(char *b, int32_t v, int32_t w)
{
    char t[12];
    int32_t n = 0, neg = v < 0;
    uint32_t u = (uint32_t)(neg ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    while (n < w && n < 11)
        t[n++] = '0';
    if (neg)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

static void ui_circle(int32_t cx, int32_t cy, int32_t r, uint16_t c)   /* midpoint circle, one pixel wide */
{
    int32_t x = r, y = 0, e = 1 - r;
    while (x >= y) {
        cv_pset(cx + x, cy + y, c);
        cv_pset(cx + y, cy + x, c);
        cv_pset(cx - y, cy + x, c);
        cv_pset(cx - x, cy + y, c);
        cv_pset(cx - x, cy - y, c);
        cv_pset(cx - y, cy - x, c);
        cv_pset(cx + y, cy - x, c);
        cv_pset(cx + x, cy - y, c);
        y++;
        if (e < 0)
            e += 2 * y + 1;
        else {
            x--;
            e += 2 * (y - x) + 1;
        }
    }
}

static void ui_disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)   /* a filled circle, row by row */
{
    int32_t y, x = r;
    if (r <= 0) {
        cv_pset(cx, cy, c);
        return;
    }
    for (y = 0; y <= r; y++) {
        while (x > 0 && x * x + y * y > r * r + r)
            x--;
        cv_rect(cx - x, cy + y, 2 * x + 1, 1, c);
        if (y)
            cv_rect(cx - x, cy - y, 2 * x + 1, 1, c);
    }
}

static void ui_dot(int32_t x, int32_t y, int32_t s, uint16_t c) { cv_rect(x - s / 2, y - s / 2, s, s, c); }

/* the point at radius r, angle a (turns, 0 = up, clockwise) */
static void ui_polar(int32_t cx, int32_t cy, float r, float a, int32_t *x, int32_t *y)
{
    *x = cx + (int32_t)(r * fm_sin_turns(a) + (r * fm_sin_turns(a) >= 0.0f ? 0.5f : -0.5f));
    *y = cy - (int32_t)(r * fm_sin_turns(a + 0.25f) + (r * fm_sin_turns(a + 0.25f) >= 0.0f ? 0.5f : -0.5f));
}

static void ui_brackets(int32_t x, int32_t y, int32_t w, int32_t h, int32_t l, uint16_t c)   /* HUD corners */
{
    cv_rect(x, y, l, 1, c);
    cv_rect(x, y, 1, l, c);
    cv_rect(x + w - l, y, l, 1, c);
    cv_rect(x + w - 1, y, 1, l, c);
    cv_rect(x, y + h - 1, l, 1, c);
    cv_rect(x, y + h - l, 1, l, c);
    cv_rect(x + w - l, y + h - 1, l, 1, c);
    cv_rect(x + w - 1, y + h - l, 1, l, c);
}

/* an OP-XY gauge: a three-quarter arc, lower left round to lower right, lit to v (0..1) */
static void ui_gauge(int32_t cx, int32_t cy, int32_t r, float v, uint16_t on, uint16_t off)
{
    int32_t i, x0, y0, x1, y1, seg = 30, lit = (int32_t)(v * (float)seg + 0.5f);
    for (i = 0; i < seg; i++) {
        float a0 = 0.625f + 0.75f * (float)i / (float)seg, a1 = 0.625f + 0.75f * (float)(i + 1) / (float)seg;
        uint16_t c = i < lit ? on : off;
        ui_polar(cx, cy, (float)r, a0, &x0, &y0);
        ui_polar(cx, cy, (float)r, a1, &x1, &y1);
        cv_line(x0, y0, x1, y1, c);
        ui_polar(cx, cy, (float)(r - 1), a0, &x0, &y0);
        ui_polar(cx, cy, (float)(r - 1), a1, &x1, &y1);
        cv_line(x0, y0, x1, y1, c);
    }
}
