/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* The family forms (WAVEFORM OPTICS): one solid, shaded shape a family, in the track's colour, lit from the top left
 * (a gradient from a light shade of the colour to a deep one). Each moves with the track's four knobs and swells at a
 * hit. Drawn in horizontal runs through the band (ui_band): only the rows in the band are touched.
 *   KICKS & THUDS     a sphere on a ring        CLAPS & HATS      shards
 *   METALS & BELLS    nested rings              ZAPS & LASERS     beams meeting at a point
 *   PINGS & BLOOPS    rising spheres            TICKS & STRINGS   strings, one plucked
 *   GLITCH & TEXTURE  a pixel cloud breaking    TONES             a wave
 *   FM LAB            a spectrum: the carrier and its sidebands
 *   LOWS              a sphere dropped on water BODIES            wood blocks as stairs
 *   TICKS             a grid of points, some lit GRAINS            hatching
 * Every form: (cx, cy, r, knobs p[4] 0..1, pulse 0..1, light, deep). light == deep: flat (the PRESET overlay). */

/* ------------------------------------------------------------------ shading --- */
static uint16_t fx_mix(uint16_t a, uint16_t b, float t)   /* RGB565, t 0 (a) .. 1 (b) */
{
    int32_t ar = a >> 11, ag = a >> 5 & 63, ab = a & 31, br = b >> 11, bg = b >> 5 & 63, bb = b & 31;
    int32_t k = (int32_t)(fm_clampf(t, 0.0f, 1.0f) * 256.0f);
    return (uint16_t)(((ar + ((br - ar) * k >> 8)) << 11) | ((ag + ((bg - ag) * k >> 8)) << 5) | (ab + ((bb - ab) * k >> 8)));
}

#define FX_LEVELS 32
typedef struct {
    uint16_t lut[FX_LEVELS];
    float ox, oy, ax, ay;                /* t = (x - ox) ax + (y - oy) ay, 0..1 along the light */
} fx_grad_t;

/* a gradient from light at (x0, y0) to deep at (x1, y1) */
static uint16_t fx_mid = 0;              /* the pure colour between light and deep (0: a straight blend) */
/* a family's own gradient (WAVEFORM OPTICS): two to four colours, first to last along the light. While fx_ramp is
 * set, forms draw in it instead of light .. deep (the EDIT page, the splash). */
typedef struct {
    uint16_t c[4];
    uint8_t n;
} fx_ramp_t;
static const fx_ramp_t *fx_ramp = 0;
static uint16_t fx_ramp_at(const fx_ramp_t *rp, float t)
{
    float u = fm_clampf(t, 0.0f, 1.0f) * (float)(rp->n - 1u);
    int32_t i = (int32_t)u;
    if (i >= (int32_t)rp->n - 1)
        return rp->c[rp->n - 1u];
    return fx_mix(rp->c[i], rp->c[i + 1], u - (float)i);
}
static void fx_grad(fx_grad_t *g, uint16_t light, uint16_t deep, float x0, float y0, float x1, float y1)
{
    float dx = x1 - x0, dy = y1 - y0, l2 = dx * dx + dy * dy;
    uint32_t i;
    for (i = 0; i < FX_LEVELS; i++) {
        float t = (float)i / (float)(FX_LEVELS - 1);
        if (fx_ramp && light != deep)
            g->lut[i] = fx_ramp_at(fx_ramp, t);
        else if (fx_mid && light != deep)
            g->lut[i] = t < 0.45f ? fx_mix(light, fx_mid, t / 0.45f) : fx_mix(fx_mid, deep, (t - 0.45f) / 0.55f);
        else
            g->lut[i] = fx_mix(light, deep, t);
    }
    g->ox = x0;
    g->oy = y0;
    g->ax = l2 > 0.0f ? dx / l2 : 0.0f;
    g->ay = l2 > 0.0f ? dy / l2 : 0.0f;
}

static int fx_row_in(int32_t y) { return y >= ui_band_y + cv_y0 && y < ui_band_y + cv_y1; }

/* screen row y, columns x0 .. x1-1, shaded: runs of one level at a time */
static void fx_span(const fx_grad_t *g, int32_t y, int32_t x0, int32_t x1)
{
    float t, dt = g->ax;
    int32_t x, run = x0, lv, lv0;
    if (x0 < 0)
        x0 = 0;
    if (x1 > 240)
        x1 = 240;
    if (x1 <= x0 || !fx_row_in(y))
        return;
    t = ((float)x0 - g->ox) * g->ax + ((float)y - g->oy) * g->ay;
    lv0 = clamp((int32_t)(t * (float)FX_LEVELS), 0, FX_LEVELS - 1);
    run = x0;
    for (x = x0 + 1; x <= x1; x++) {
        t += dt;
        lv = x < x1 ? clamp((int32_t)(t * (float)FX_LEVELS), 0, FX_LEVELS - 1) : -1;
        if (lv != lv0) {
            cv_rect(run, y, x - run, 1, g->lut[lv0]);
            run = x;
            lv0 = lv;
        }
    }
}

static void fx_disc(const fx_grad_t *g, float cx, float cy, float r)
{
    int32_t y;
    for (y = (int32_t)(cy - r); y <= (int32_t)(cy + r); y++) {
        float dy = (float)y + 0.5f - cy, w2 = r * r - dy * dy, w;
        if (w2 <= 0.0f || !fx_row_in(y))
            continue;
        w = fm_sqrtf(w2);
        fx_span(g, y, (int32_t)(cx - w + 0.5f), (int32_t)(cx + w + 0.5f));
    }
}

/* inside the circle (cx, cy, r), outside (hx, hy, hr): a ring, or a crescent when the hole is off centre */
static void fx_crescent(const fx_grad_t *g, float cx, float cy, float r, float hx, float hy, float hr)
{
    int32_t y;
    for (y = (int32_t)(cy - r); y <= (int32_t)(cy + r); y++) {
        float fy = (float)y + 0.5f, dy = fy - cy, w2 = r * r - dy * dy, w, hd = fy - hy, h2 = hr * hr - hd * hd;
        int32_t a, b;
        if (w2 <= 0.0f || !fx_row_in(y))
            continue;
        w = fm_sqrtf(w2);
        a = (int32_t)(cx - w + 0.5f);
        b = (int32_t)(cx + w + 0.5f);
        if (h2 > 0.0f) {                 /* the hole cuts the row in two */
            float hw = fm_sqrtf(h2);
            int32_t ha = (int32_t)(hx - hw + 0.5f), hb = (int32_t)(hx + hw + 0.5f);
            fx_span(g, y, a, ha < b ? ha : b);
            fx_span(g, y, hb > a ? hb : a, b);
        } else
            fx_span(g, y, a, b);
    }
}

/* an elliptical band: inside (rx, ry), outside (rx - th, ry - th * ry / rx); only rows ymin .. ymax */
static void fx_ellipse_ring(const fx_grad_t *g, float cx, float cy, float rx, float ry, float th, int32_t ymin, int32_t ymax)
{
    float irx = rx - th, iry = ry - th * ry / rx;
    int32_t y;
    for (y = (int32_t)(cy - ry); y <= (int32_t)(cy + ry); y++) {
        float dy = (float)y + 0.5f - cy, o = 1.0f - dy * dy / (ry * ry), w, iw;
        if (o <= 0.0f || y < ymin || y > ymax || !fx_row_in(y))
            continue;
        w = rx * fm_sqrtf(o);
        o = iry > 0.5f ? 1.0f - dy * dy / (iry * iry) : -1.0f;
        if (o > 0.0f) {
            iw = irx * fm_sqrtf(o);
            fx_span(g, y, (int32_t)(cx - w + 0.5f), (int32_t)(cx - iw + 0.5f));
            fx_span(g, y, (int32_t)(cx + iw + 0.5f), (int32_t)(cx + w + 0.5f));
        } else
            fx_span(g, y, (int32_t)(cx - w + 0.5f), (int32_t)(cx + w + 0.5f));
    }
}

/* a polygon (n points, x y pairs), filled even-odd by scanlines */
static void fx_poly(const fx_grad_t *g, const float *v, uint32_t n)
{
    float ymin = v[1], ymax = v[1];
    uint32_t i;
    int32_t y;
    for (i = 1; i < n; i++) {
        ymin = fm_minf(ymin, v[2 * i + 1]);
        ymax = fm_maxf(ymax, v[2 * i + 1]);
    }
    for (y = (int32_t)ymin; y <= (int32_t)ymax; y++) {
        float fy = (float)y + 0.5f, xs[8];
        uint32_t m = 0, a, b;
        if (!fx_row_in(y))
            continue;
        for (i = 0; i < n && m < 8u; i++) {
            float x0 = v[2 * i], y0 = v[2 * i + 1], x1 = v[2 * ((i + 1) % n)], y1 = v[2 * ((i + 1) % n) + 1];
            if ((y0 <= fy && y1 > fy) || (y1 <= fy && y0 > fy))
                xs[m++] = x0 + (fy - y0) * (x1 - x0) / (y1 - y0);
        }
        for (a = 1; a < m; a++)          /* sort the crossings */
            for (b = a; b > 0 && xs[b - 1] > xs[b]; b--) {
                float t = xs[b];
                xs[b] = xs[b - 1];
                xs[b - 1] = t;
            }
        for (a = 0; a + 1 < m; a += 2)
            fx_span(g, y, (int32_t)(xs[a] + 0.5f), (int32_t)(xs[a + 1] + 0.5f));
    }
}

static void fx_box(const fx_grad_t *g, int32_t x, int32_t y, int32_t w, int32_t h)
{
    int32_t j;
    for (j = 0; j < h; j++)
        fx_span(g, y + j, x, x + w);
}

/* ------------------------------------------------------------------- forms --- */
/* KICKS & THUDS: a sphere resting in a ring. DRIVE: the sphere's size; DROP: how wide the ring spreads; SPEED: how
 * flat it lies; a hit presses the ring out. */
static void form_kick(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    float sr = r * (0.52f + 0.14f * p[3]), sy = (float)cy - r * 0.18f;
    float rx = r * (0.86f + 0.14f * p[0]) * (1.0f + 0.10f * pulse), ry = rx * (0.34f - 0.08f * p[1]);
    float ey = sy + sr * 0.86f, th = r * 0.30f;
    fx_grad(&g, light, deep, (float)cx - rx, ey, (float)cx + rx, ey);
    fx_ellipse_ring(&g, (float)cx, ey, rx, ry, th, -1000, 1000);
    fx_grad(&g, light, deep, (float)cx - sr * 0.7f, sy - sr * 0.7f, (float)cx + sr * 0.7f, sy + sr * 0.7f);
    fx_disc(&g, (float)cx, sy, sr);
    fx_grad(&g, light, deep, (float)cx - rx, ey, (float)cx + rx, ey);   /* the ring's front, over the sphere */
    fx_ellipse_ring(&g, (float)cx, ey, rx, ry, th, (int32_t)(ey + ry * 0.35f), 1000);
}

/* CLAPS & HATS: shards. BURSTS: how many (1 .. 4); SPACE: how far apart; TAIL: how tall; RESO: how thin. */
static void form_shards(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    int32_t n = 1 + (int32_t)(p[0] * 3.99f), i;
    float gap = r * (0.44f + 0.16f * p[1]), h = r * (0.70f + 0.25f * p[3]) * (1.0f + 0.08f * pulse);
    float w = r * (0.22f - 0.08f * p[2]);
    fx_grad(&g, light, deep, (float)cx - r * 0.6f, (float)cy - h, (float)cx + r * 0.6f, (float)cy + h);
    for (i = 0; i < n; i++) {
        float x = (float)cx + gap * ((float)i - (float)(n - 1) * 0.5f), y = (float)cy;
        float v[12] = {x - h * 0.55f, y + h,         /* the bottom tip */
                       x - w * 0.9f, y + h * 0.05f, x - w * 0.1f, y - h * 0.22f,
                       x + h * 0.55f, y - h,         /* the top tip */
                       x + w * 0.9f, y - h * 0.05f, x + w * 0.1f, y + h * 0.22f};
        fx_poly(&g, v, 6);
    }
}

/* METALS & BELLS: rings inside rings, each pushed off towards the top right, so each is a crescent, thick at the
 * bottom left. INDEX: how many (2 .. 4); RATIO: how far off centre; BEND: how thick; DECAY: the gap between them.
 * A hit swells them. */
static void form_rings(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    int32_t n = 2 + (int32_t)(p[1] * 2.99f), i;
    float R = r * (0.88f + 0.06f * pulse), off = 0.08f + 0.10f * p[0], th = 0.10f + 0.08f * p[2], gap = 0.92f - 0.10f * p[3];
    float x = (float)cx - R * 0.05f, y = (float)cy + R * 0.05f;
    fx_grad(&g, light, deep, (float)cx - R, (float)cy - R, (float)cx + R, (float)cy + R);
    for (i = 0; i < n && R > 3.0f; i++) {
        float hx = x + R * off, hy = y - R * off, hr = R * (1.0f - off - th);
        fx_crescent(&g, x, y, R, hx, hy, hr);
        R = hr * gap;                    /* the next ring inside the hole, touching its top right */
        x = hx + (hr - R) * 0.55f;
        y = hy - (hr - R) * 0.55f;
    }
}

/* ZAPS & LASERS: beams narrowing to one point. DIVE: how many (1 .. 3, 3 for most); SPEED: how sharp; RESO: how
 * wide each beam starts; DECAY: how long. A hit throws the point out. */
static void form_beams(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    int32_t n = 2 + (int32_t)(p[0] * 1.99f), i;
    float L = (float)cx - r * 0.85f, tip = (float)cx + r * (0.55f + 0.35f * p[3]) + r * 0.12f * pulse;
    float hh = r * (0.13f + 0.12f * p[2]), spread = r * (0.70f - 0.20f * p[1]);
    fx_grad(&g, light, deep, L, (float)cy, tip, (float)cy);
    for (i = 0; i < n; i++) {
        float yc = (float)cy + (n == 1 ? 0.0f : spread * ((float)i / (float)(n - 1) * 2.0f - 1.0f));
        float v[6] = {L, yc - hh, tip, (float)cy, L, yc + hh};
        fx_poly(&g, v, 3);
    }
}

/* PINGS & BLOOPS: spheres rising, small to large. GLIDE: how many (2 .. 4); SHAPE: how fast they grow; DECAY: how
 * high they climb. A hit swells them. */
static void form_spheres(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    int32_t n = 3 + (int32_t)(p[0] * 1.99f), i;
    float grow = 1.35f + 0.5f * p[1], rise = 0.75f + 0.25f * p[3], s = 1.0f, tot = 0.0f;
    float sz[4];
    for (i = 0; i < n; i++) {            /* sizes, scaled so the chain fits */
        sz[i] = s;
        tot += 2.0f * s;
        s *= grow;
    }
    s = r * 2.3f / tot;
    {
        float x = (float)cx - r * 0.95f, y = (float)cy + r * 0.80f * rise;
        for (i = 0; i < n; i++) {
            float rr = sz[i] * s * (1.0f + 0.12f * pulse);
            x += rr * 0.92f;
            y -= rr * 0.85f * rise;
            fx_grad(&g, light, deep, x - rr, y - rr, x + rr * 0.7f, y + rr * 0.7f);
            fx_disc(&g, x, y, rr);
            x += rr * 0.92f;
            y -= rr * 0.85f * rise;
        }
    }
}

/* TICKS & STRINGS: strings in parallel; one, struck, runs from its row on the left up to the row above on the right.
 * MATTER: how many (4 .. 5); TONE: where it is struck; DECAY: how long; STRIKE: how steep the bend. A hit shakes it. */
static void form_strings(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    int32_t n = 4 + (int32_t)(p[0] * 1.99f), i, th = (int32_t)(r * 0.07f) + 1;
    float w = r * (1.55f + 0.25f * p[2]), x0 = (float)cx - w * 0.5f, gap = r * 0.95f / (float)(n - 1);
    float y0 = (float)cy - gap * (float)(n - 1) * 0.5f, at = x0 + w * (0.38f + 0.30f * p[1]);
    float k = r * (0.28f - 0.16f * p[3]), shake = pulse > 0.3f ? pulse * 2.0f : 0.0f;
    fx_grad(&g, light, deep, x0, (float)cy, x0 + w, (float)cy);
    for (i = 0; i < n; i++) {
        float y = y0 + gap * (float)i;
        if (i == 1) {                    /* the row the struck string rises to: only its right part */
            fx_box(&g, (int32_t)x0, (int32_t)y, (int32_t)(at - x0 - k * 0.3f), th / 2 > 0 ? th / 2 : 1);   /* a trace on the left */
            fx_box(&g, (int32_t)(at + k), (int32_t)y, (int32_t)(x0 + w - at - k), th);
        } else if (i == 2) {             /* the struck string: its left part, then the ramp up */
            float v[8] = {at, y + shake, at + k, y - gap + shake, at + k, y - gap + (float)th, at, y + (float)th};
            fx_box(&g, (int32_t)x0, (int32_t)y, (int32_t)(at - x0) + 1, th);
            fx_poly(&g, v, 4);
        } else
            fx_box(&g, (int32_t)x0, (int32_t)y, (int32_t)w, th);
    }
}

/* GLITCH & TEXTURE: a block of pixels coming apart to the right. RATE: how fine; RANGE: how far it scatters; CRUSH:
 * how solid the block; DECAY: how many fragments. While it sounds the break moves. */
static void form_cloud(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    int32_t c = r > 30.0f ? (int32_t)(r * (0.15f - 0.05f * p[0])) : 3, n = (int32_t)(r * 1.8f) / c, i, j;
    uint32_t seed = pulse > 0.05f ? plat_ms() / 70u : 11u;
    float x0 = (float)cx - r * 0.95f;
    if (c < 2)
        c = 2;
    fx_grad(&g, light, deep, x0, (float)cy - r, x0 + r * 1.9f, (float)cy + r);
    for (j = 0; j < n; j++)
        for (i = 0; i < n; i++) {
            float fx = (float)i / (float)n, fy = ((float)j + 0.5f) / (float)n - 0.5f;
            float body = 0.42f + 0.12f * p[2] - fy * fy * 1.2f;    /* the solid block, rounded */
            uint32_t h = ((uint32_t)(i + 3) * 2654435761u) ^ ((uint32_t)(j + 5) * 2246822519u) ^ (seed * 374761393u);
            float u = (float)(h & 1023u) / 1023.0f, keep;
            int32_t dx = 0, dy = 0, sz = c;
            if (fx < fy * fy * 1.1f + 0.04f * (float)((h >> 24) & 3u))
                continue;                    /* the left edge: rounded and ragged */
            if (fx < body)
                keep = u < 0.93f;            /* solid, a few holes */
            else
                keep = u < (0.35f + 0.35f * p[3]) * (1.0f - (fx - body) / (1.0f - body + 0.01f));
            if (!keep)
                continue;
            if (fx >= body) {                /* fragments: thrown, some smaller */
                dx = (int32_t)(((h >> 12) & 7u)) * (int32_t)(p[1] * (float)c * 0.4f);
                dy = (int32_t)(((h >> 16) & 3u)) - 1;
                sz = (h >> 20) & 1u ? c / 2 + 1 : c - 1;
            }
            fx_box(&g, (int32_t)x0 + i * c + dx, cy - n * c / 2 + j * c + dy, sz, sz);
        }
}

/* TONES: a wave. GLIDE/the first knob: how many cycles (1 .. 2.5); the second: how thick; the last: how tall. A hit
 * makes it taller. */
static void form_wave_solid(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    float w = r * 1.75f, x0 = (float)cx - w * 0.5f, cyc = 1.5f + 1.0f * p[0];
    float amp = r * (0.38f + 0.22f * p[3]) * (1.0f + 0.15f * pulse), th = r * (0.13f + 0.06f * p[1]) + 1.0f;
    int32_t x, xn = (int32_t)w;
    fx_grad(&g, light, deep, x0, (float)cy, x0 + w, (float)cy);
    for (x = 0; x <= xn; x++) {          /* each column: the band around the curve, wide where it is steep */
        float u = (float)x / w, y = (float)cy - amp * fm_sin_turns(u * cyc - 0.25f);
        float u2 = ((float)x + 1.0f) / w, y2 = (float)cy - amp * fm_sin_turns(u2 * cyc - 0.25f);
        float a = fm_minf(y, y2) - th, b = fm_maxf(y, y2) + th;
        int32_t yy;
        for (yy = (int32_t)a; yy <= (int32_t)b; yy++)
            fx_span(&g, yy, (int32_t)x0 + x, (int32_t)x0 + x + 1);
    }
}

/* FM LAB: a spectrum, the way FM draws one: the carrier's line in the middle, its sidebands either side, each line
 * topped by a sphere and shorter the further out. RATIO: how far apart; INDEX: how many (1 .. 4 a side) and how
 * slowly they shrink; SWEEP: the spectrum leaning, the high side taller; DECAY: how tall. A hit lifts them. */
static void form_spectrum(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    int32_t n = 1 + (int32_t)(p[1] * 3.99f), k;
    float base = (float)cy + r * 0.78f, gap = r * (0.24f + 0.08f * p[0]), th = r * 0.05f + 0.75f;
    float h0 = r * (1.05f + 0.35f * p[3]) * (1.0f + 0.12f * pulse), fall = 0.48f + 0.22f * p[1];
    float ball = th * 1.9f, lean = 0.45f * p[2];
    if (gap * (float)n > r * 0.86f)
        gap = r * 0.86f / (float)n;      /* (the widest spectrum still inside the form's square) */
    fx_grad(&g, light, deep, (float)cx - r, base - h0, (float)cx + r, base);
    for (k = -n; k <= n; k++) {
        int32_t a = k < 0 ? -k : k, i;
        float h = h0, x = (float)cx + gap * (float)k;
        for (i = 0; i < a; i++)
            h *= fall;
        h *= 1.0f + lean * (float)k / (float)n;   /* SWEEP: the high side up, the low side down */
        if (h < ball * 2.2f)
            h = ball * 2.2f;
        fx_box(&g, (int32_t)(x - th + 0.5f), (int32_t)(base - h + ball), (int32_t)(th * 2.0f + 0.5f), (int32_t)(h - ball));
        fx_disc(&g, x, base - h + ball, a ? ball : ball * 1.35f);
    }
    fx_box(&g, (int32_t)((float)cx - gap * (float)n - ball), (int32_t)base, (int32_t)(2.0f * (gap * (float)n + ball)), (int32_t)th);
}

/* LOWS: a heavy sphere dropped on still water, the rings spreading under it. INDEX: how big; SWEEP: how high above
 * the water; DECAY: how many rings (1 .. 3), how far out. A hit swells the rings. */
static void form_well(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    int32_t n = 1 + (int32_t)(p[3] * 2.99f), i;
    float wy = (float)cy + r * 0.52f, sr = r * (0.40f + 0.12f * p[1]), sy = wy - sr * (0.9f + 0.5f * p[2]);
    for (i = n - 1; i >= 0; i--) {       /* the far rings first */
        float rx = r * (0.42f + 0.24f * (float)i) * (1.0f + 0.12f * pulse), ry = rx * 0.26f;
        fx_grad(&g, light, deep, (float)cx - rx, wy - ry, (float)cx + rx, wy + ry);
        fx_ellipse_ring(&g, (float)cx, wy, rx, ry, r * 0.07f + 0.6f, -1000, 1000);
    }
    fx_grad(&g, light, deep, (float)cx - sr * 0.7f, sy - sr * 0.7f, (float)cx + sr * 0.7f, sy + sr * 0.7f);
    fx_disc(&g, (float)cx, sy, sr);
}

/* BODIES: wood blocks stacked as stairs, each a face and a lighter top. INDEX: how many (2 .. 4); RATIO: how they
 * shrink; DECAY: how tall. A hit lifts the top one. */
static void form_blocks(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    int32_t n = 2 + (int32_t)(p[1] * 2.99f), i;
    float w = r * 0.86f, h = r * (0.62f + 0.18f * p[3]), shrink = 0.84f - 0.12f * p[0];
    float x = (float)cx - r * 0.92f, base = (float)cy + r * 0.80f, step = r * 1.30f / (float)n;
    for (i = 0; i < n; i++) {
        float lift = i == n - 1 ? 0.10f * pulse * r : 0.0f, top = base - h - lift, d = w * 0.30f;
        float face[8] = {x, base, x + w, base, x + w, top, x, top};
        float lid[8] = {x, top, x + w, top, x + w + d, top - d * 0.6f, x + d, top - d * 0.6f};
        fx_grad(&g, light, deep, x, top - d, x + w, base);
        fx_poly(&g, face, 4);
        fx_grad(&g, light, light, x, top, x + w, top);
        fx_poly(&g, lid, 4);
        x += step;
        base -= h * 0.38f;
        w *= shrink;
        h *= shrink;
    }
}

/* TICKS: a grid of sixteen points, some lit large, the rest pin-pricks (the hits sparse, like the references').
 * FREQ: which; RESO: how large; DECAY: how many. A hit lights them up. */
static void form_dots(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    uint32_t i, seed = 0x9E37u * (1u + (uint32_t)(p[0] * 15.0f)), lit = 3u + (uint32_t)(p[3] * 6.0f);
    float gap = r * 0.46f, big = r * (0.11f + 0.07f * p[1]) * (1.0f + 0.25f * pulse), small = r * 0.035f + 0.8f;
    fx_grad(&g, light, deep, (float)cx - r, (float)cy - r, (float)cx + r, (float)cy + r);
    for (i = 0; i < 16u; i++) {
        float x = (float)cx + gap * ((float)(i & 3u) - 1.5f), y = (float)cy + gap * ((float)(i >> 2) - 1.5f);
        seed = seed * 1103515245u + 12345u;
        fx_disc(&g, x, y, (seed >> 16) % 16u < lit ? big : small);
    }
}

/* GRAINS: hatching, parallel strokes of uneven length, the way noise looks drawn. FREQ: how many (3 .. 6); RESO:
 * how thick; DECAY: how long. A hit stretches them. */
static void form_hatch(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t light, uint16_t deep)
{
    fx_grad_t g;
    int32_t n = 3 + (int32_t)(p[0] * 3.99f), i;
    float th = r * (0.07f + 0.06f * p[1]), gap = r * 1.5f / (float)n;
    static const float LEN[6] = {0.7f, 1.0f, 0.55f, 0.9f, 0.62f, 0.82f};
    fx_grad(&g, light, deep, (float)cx - r, (float)cy - r, (float)cx + r, (float)cy + r);
    for (i = 0; i < n; i++) {
        float o = gap * ((float)i - (float)(n - 1) * 0.5f);   /* across the strokes */
        float l = r * LEN[i] * (0.6f + 0.4f * p[3]) * (1.0f + 0.15f * pulse);
        float mx = (float)cx + o * 0.7071f, my = (float)cy + o * 0.7071f;   /* the stroke's middle, along (1, -1) */
        float ax = l * 0.7071f, ay = -l * 0.7071f, tx = th * 0.7071f, ty = th * 0.7071f;
        float v[8] = {mx - ax - tx, my - ay - ty, mx + ax - tx, my + ay - ty, mx + ax + tx, my + ay + ty, mx - ax + tx, my - ay + ty};
        fx_poly(&g, v, 4);
    }
}
