/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* LASER: lasers and pitch dives. A saw diving from octaves above the note, through a resonant low-pass that dives
 * with it.
 *   DIVE   how far it falls, 0 .. 6 octaves
 *   SPEED  how fast, 600 ms .. 4 ms
 *   RESO   the low-pass's resonance: a whistle on top
 *   DECAY  the hit's length, 20 ms .. 1.5 s
 * Hidden: h0 saw to square, h1 the filter opened further over the pitch, h2 above half: a rise, not a dive, h3 noise
 * in the beam.
 * Form: a beam (laser_glyph). */
#define LASER_VOICES 4

typedef struct {
    svf_t f;
    float ph, fbase, dive, denv, kd, env, k, res, vel, sq, track, nz;
    uint32_t age, noise;
    uint8_t rise;
    uint8_t on, bus;
    uint32_t stamp;
} laser_voice_t;
static laser_voice_t laser_v[LASER_VOICES];
static uint32_t laser_age;

static void laser_hit(int32_t note, float vel, const float *p, const float *h)
{
    uint32_t i, pick = 0, oldest = 0xFFFFFFFFu;
    laser_voice_t *v;
    for (i = 0; i < LASER_VOICES; i++) {
        if (!laser_v[i].on) {
            pick = i;
            break;
        }
        if (laser_v[i].age < oldest) {
            oldest = laser_v[i].age;
            pick = i;
        }
    }
    if (!h)
        h = DSP_ZERO4;
    v = &laser_v[pick];
    v->on = 0;
    v->f.ic1 = v->f.ic2 = 0.0f;
    v->ph = 0.0f;
    v->fbase = dsp_note_f((float)note);
    v->dive = p[0] * 6.0f;
    v->denv = 1.0f;
    v->kd = dsp_fall(0.6f * fm_exp2f(-p[1] * 7.2f));
    v->env = 1.0f;
    v->k = dsp_fall(0.02f * fm_exp2f(p[3] * 6.2f));
    v->res = 2.0f - 1.85f * p[2];
    v->vel = vel;
    v->sq = h[0];
    v->track = 3.0f + 4.0f * h[1];
    v->rise = h[2] > 0.5f;
    v->nz = h[3] * 0.8f;
    v->age = ++laser_age;
    v->noise = 0x41C64E6Du * laser_age;
    v->on = 1;
    v->bus = dsp_bus < DSP_NBUS ? dsp_bus : 0u;
    v->stamp = dsp_stamp;
    inst_hits++;
}

static void laser_render(float *l0, float *r0, uint32_t n)   /* each voice into its bus (bus_l, bus_r) */
{
    (void)l0;
    (void)r0;
    float level = 0.0f;
    uint32_t i, j;
    for (j = 0; j < LASER_VOICES; j++) {
        laser_voice_t *v = &laser_v[j];
        float inc = 0.0f;
        svf_c_t fc = svf_coef(0.1f, 1.0f);
        if (!v->on)
            continue;
        dsp_cost_to(v->bus);   /* (0.32: the CPU monitor) */
        float *l = bus_l[v->bus], *r = bus_r[v->bus];
        for (i = 0; i < n; i++) {
            float s;
            if ((i & 15u) == 0u) {               /* the pitch and the filter, every 16 samples */
                float hz = v->fbase * fm_exp2f(v->dive * (v->rise ? 1.0f - v->denv : v->denv));
                fc = svf_coef(svf_g(fm_minf(hz * v->track, 16000.0f)), v->res);
                inc = fm_minf(hz, 18000.0f) / SR;
            }
            v->ph += inc;
            v->ph -= fm_floorf(v->ph);
            s = (1.0f - v->sq) * (2.0f * v->ph - 1.0f) + v->sq * (v->ph < 0.5f ? 0.8f : -0.8f) + v->nz * dsp_noise(&v->noise);
            s = svf_tick(&v->f, s, &fc).lp * v->env * v->vel * 0.42f;
            l[i] += s * (j & 1u ? 0.7f : 1.0f);
            r[i] += s * (j & 1u ? 1.0f : 0.7f);
            v->denv *= v->kd;
            v->env *= v->k;
        }
        level += v->env * v->vel;
        if (v->env < 0.001f)            /* -60 dB: done */
            v->on = 0;
    }
    inst_level[I_LASER] = level;
}

/* Form: a beam. A line falling as far as DIVE says, chevrons along it (closer with SPEED), parallel glow lines
 * (RESO), and as long as DECAY. A hit thickens it. */
static void laser_glyph(int32_t cx, int32_t cy, float r, const float *p, float pulse, uint16_t ink, uint16_t echo)
{
    float len = r * (0.9f + 0.8f * p[3]), fall = r * 0.9f * p[0];
    int32_t x0 = cx - (int32_t)(len * 0.5f), y0 = cy - (int32_t)(fall * 0.5f), x1 = cx + (int32_t)(len * 0.5f);
    int32_t y1 = cy + (int32_t)(fall * 0.5f), i, chev = 2 + (int32_t)(p[1] * 5.99f), glow = (int32_t)(p[2] * 2.99f);
    for (i = -glow; i <= glow; i++)
        if (i)
            cv_line(x0, y0 + 4 * i, x1, y1 + 4 * i, echo);
    cv_line(x0, y0, x1, y1, ink);
    cv_line(x0, y0 + 1, x1, y1 + 1, ink);
    if (pulse > 0.3f)
        cv_line(x0, y0 - 1, x1, y1 - 1, ink);
    for (i = 1; i <= chev; i++) {                             /* chevrons riding the beam */
        int32_t x = x0 + (x1 - x0) * i / (chev + 1), y = y0 + (y1 - y0) * i / (chev + 1), s = (int32_t)(r * 0.12f) + 2;
        cv_line(x - s, y - s, x, y, ink);
        cv_line(x - s, y + s, x, y, ink);
    }
    ui_disc(x1, y1, (int32_t)(r * 0.07f) + 1, ink);
}

/* a track's older voices, faded out in about 10 ms: the voices on bus started before stamp (bank_choke) */
static void laser_choke(uint32_t bus, uint32_t before)
{
    uint32_t j;
    for (j = 0; j < LASER_VOICES; j++) {
        laser_voice_t *v = &laser_v[j];
        if (!v->on || v->bus != bus || v->stamp >= before)
            continue;
        {
            v->k = fm_minf(v->k, 0.985f);
        }
    }
}
