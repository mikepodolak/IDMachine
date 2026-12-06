/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* Living glyphs: each instrument's sign, drawn from its current settings, so turning a knob reshapes it and every
 * hit makes it pulse. p[] are the instrument's four knobs, 0..1; pulse is the last hit's envelope, 0..1.
 *
 * METAL (FM metal): an n-armed star.
 *   RATIO  the number of arms, 3 .. 9 (the modulator's ratio: more arms, more inharmonic partials)
 *   INDEX  barbs along each arm and the arrowhead's spread (the index: brighter, sharper)
 *   BEND   the star's twist (the second carrier bent away from the first)
 *   DECAY  rings echoing the arms' tips (the tail) */
static void glyph_metal(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo)
{
    int32_t n = 3 + (int32_t)(p[0] * 6.99f), k, j, barbs = (int32_t)(p[1] * 3.99f), rings = (int32_t)(p[2 + 1] * 3.99f);
    float step = 1.0f / (float)n, twist = p[2] * step * 0.5f, reach = r * (0.62f + 0.32f * pulse), core = r * 0.16f;
    float head = r * (0.10f + 0.16f * p[1]), barb = r * (0.05f + 0.10f * p[1]);
    for (j = 0; j < rings; j++) {        /* the tail: n-gons through the tips, further out, dimmer */
        float rr = reach + r * 0.12f * (float)(j + 1);
        int32_t x0, y0, x1, y1;
        for (k = 0; k < n; k++) {
            ui_polar(cx, cy, rr, twist * (float)(j + 2) + step * (float)k, &x0, &y0);
            ui_polar(cx, cy, rr, twist * (float)(j + 2) + step * (float)(k + 1), &x1, &y1);
            cv_line(x0, y0, x1, y1, echo);
        }
    }
    for (k = 0; k < n; k++) {
        float a = twist + step * (float)k, sx = fm_sin_turns(a), sy = fm_sin_turns(a + 0.25f);
        int32_t x0, y0, x1, y1, hx, hy;
        ui_polar(cx, cy, core, a, &x0, &y0);
        ui_polar(cx, cy, reach, a, &x1, &y1);
        cv_line(x0, y0, x1, y1, ink);
        cv_line(x0 + 1, y0, x1 + 1, y1, ink);                 /* two pixels wide: it reads at a glance */
        ui_polar(x1, y1, head, a + 0.5f - 0.09f, &hx, &hy);   /* the arrowhead, back from the tip */
        cv_line(x1, y1, hx, hy, ink);
        ui_polar(x1, y1, head, a + 0.5f + 0.09f, &hx, &hy);
        cv_line(x1, y1, hx, hy, ink);
        for (j = 0; j < barbs; j++) {    /* barbs across the arm */
            float t = core + (reach - core) * (0.35f + 0.18f * (float)j);
            int32_t mx = cx + (int32_t)(t * sx), my = cy - (int32_t)(t * sy);
            int32_t bx = (int32_t)(barb * sy), by = (int32_t)(barb * sx);
            cv_line(mx - bx, my - by, mx + bx, my + by, ink);
        }
        ui_polar(cx, cy, core, a + step, &hx, &hy);           /* the core: an n-gon */
        cv_line(x0, y0, hx, hy, ink);
    }
}
