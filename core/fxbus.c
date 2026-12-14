/* IDMachine PULSE: the FX bus (0.13): the delay and reverb (core/idm_fx.c, shared with SCAPE), and PUNCH.
 *
 * Copyright (C) 2026 Mike Podolak. MIT. */

#include "idm_fx.c"

/* ------------------------------------------------------------------------------------------------------- PUNCH --- *
 * PUNCH (0.14, all sixteen white keys 0.15): FX played by hand over the whole mix, each on while its key is held:
 * repeats of 1/8 .. 1/64 (the moment pressed, looped; a shorter one while held re-cuts the same slice), a tape stop,
 * low- and high-pass sweeps, a crush, a delay throw and a reverb wash (the dry mix sent in, its tail left to ring),
 * REVERSE (the last 1/8 backwards), a 1/16 GATE, OCT DN and OCT UP (the last 1/8 at half and twice the speed), a
 * WOBBLE (a low-pass swept each 1/8) and a ROLL (a repeat getting faster, 1/8 to 1/64). In and out without a click. */
enum { PK_R8, PK_R16, PK_R32, PK_R64, PK_STOP, PK_LP, PK_HP, PK_CRUSH, PK_THROW, PK_WASH, PK_REV, PK_GATE, PK_OCTDN,
       PK_OCTUP, PK_WOBBLE, PK_ROLL, NPK };
static const char *const PK_NAME[NPK] = {"1/8",   "1/16", "1/32",  "1/64",   "STOP",   "LP",     "HP",  "CRUSH",
                                         "THROW", "WASH", "REVRS", "GATE",   "OCT DN", "OCT UP", "WOBBL", "ROLL"};
#define PUNCH_MAX 13230u                 /* 0.3 s each side at 44.1 kHz: 1/8 at 100 BPM (slower: half as long) */
static int16_t pk_buf[2][PUNCH_MAX] PLAT_POOL;
static volatile uint32_t punch_held;     /* the PUNCH keys held (bit PK_*): from the UI, the keys' and the pads' */
static uint32_t punch_ui, punch_midi;    /* (the keys', the pads') */
static volatile uint32_t punch_seq;      /* (0.24) the PUNCH lane's, playing */
static volatile uint32_t pk_erase;       /* (0.24) REC with SEL held: the lane's steps passing erased (all of them) */
static volatile uint8_t pk_pr[NPK];      /* a pad's pressure, 1 + 0..127 (0: none came: the sweep in its own time) */

typedef struct {                         /* what PUNCH is set to (the settings), once a block */
    float bar_frames, bar_pos, sweep, reso, crush, throw_fb;   /* bar_pos: where in the bar (0..1), playing; else -1 */
} pk_par_t;

/* the modes of the buffer: the live mix (recorded), a slice looped (a repeat, ROLL, REVERSE, OCT DN, OCT UP), a stop */
enum { PM_LIVE, PM_RPT, PM_STOP, PM_REV, PM_OCTDN, PM_OCTUP, PM_ROLL };
static struct {
    uint32_t w, mode, start, len, capt, xf, laps;   /* xf: samples left of a crossfade from what was playing */
    float pos, speed;                    /* in the slice: where (frames), how fast (1, -1, 0.5, 2) */
    float r, sp, dec, lp, hp, gph, gate, held_l, held_r, hph, xl, xr, ol, or;
    svf_t f[2][2];
} pk;

static float pk_rd(uint32_t ch, float p)  /* the buffer at p (frames, wrapping), linear */
{
    int32_t i;
    float f;
    while (p < 0.0f)
        p += (float)PUNCH_MAX;
    while (p >= (float)PUNCH_MAX)
        p -= (float)PUNCH_MAX;
    i = (int32_t)p;
    f = p - (float)i;
    return ((float)pk_buf[ch][i] + ((float)pk_buf[ch][(uint32_t)(i + 1) % PUNCH_MAX] - (float)pk_buf[ch][i]) * f)
           * (1.0f / FX_DLY_Q);
}

/* before the FX bus: THROW and WASH send the dry mix in. WASH (0.26: as loud as without it): the dry mix down by
 * half as the reverb takes it, both eased over 30 ms */
static float wash_g;
static void punch_pre(float *l, float *r, uint32_t n)
{
    uint32_t h = punch_held, i;
    int thr = (int)(h >> PK_THROW & 1u), wash = (int)(h >> PK_WASH & 1u);
    float k = (float)n / (0.03f * SR), to = wash ? 1.0f : 0.0f;
    if (thr || wash || wash_g > 0.0f) {
        for (i = 0; i < n; i++) {
            float m = (l[i] + r[i]) * 0.5f, g = wash_g + (to - wash_g) * k * (float)i / (float)n;
            if (thr)
                fx_snd_d[i] += m;
            if (g > 0.0f) {
                fx_snd_r[i] += m * 0.55f * g;
                l[i] *= 1.0f - 0.5f * g;
                r[i] *= 1.0f - 0.5f * g;
            }
        }
        wash_g = fm_clampf(wash_g + (to - wash_g) * k, 0.0f, 1.0f);
        if (wash_g < 0.001f && !wash)
            wash_g = 0.0f;
        fx_sent = 1;
    }
}

static uint32_t pk_frames(float bar_frames, uint32_t div)   /* 1/div of a bar, in frames (halved till it fits) */
{
    float f = bar_frames / (float)div;
    while (f > (float)(PUNCH_MAX - 4u))
        f *= 0.5f;
    return (uint32_t)f;
}

/* after it: the buffer (repeats, the slices, the stop), the gate, the sweeps and the wobble, then the crush */
static void punch_post(float *l, float *r, uint32_t n, const pk_par_t *p)
{
    uint32_t h = punch_held, i, len = 0, mode = PM_LIVE;
    float dt = (float)n / SR, g16 = 16.0f / p->bar_frames;
    int lp = (int)(h >> PK_LP & 1u), hp = (int)(h >> PK_HP & 1u), cr = (int)(h >> PK_CRUSH & 1u);
    int gate = (int)(h >> PK_GATE & 1u), wob = (int)(h >> PK_WOBBLE & 1u);
    for (i = PK_R64 + 1u; i-- > PK_R8;)   /* the shortest repeat held wins */
        if (h >> i & 1u) {
            len = pk_frames(p->bar_frames, 8u << (i - PK_R8));
            mode = PM_RPT;
            break;
        }
    if (h >> PK_ROLL & 1u)
        mode = PM_ROLL;
    if (h >> PK_OCTUP & 1u)
        mode = PM_OCTUP;
    if (h >> PK_OCTDN & 1u)
        mode = PM_OCTDN;
    if (h >> PK_REV & 1u)
        mode = PM_REV;
    if (h >> PK_STOP & 1u)
        mode = PM_STOP;
    if (mode != pk.mode) {               /* a change: from now (a repeat, the roll), from the last 1/8 (the slices) */
        uint32_t e = pk_frames(p->bar_frames, 8u);
        pk.pos = 0.0f;
        pk.speed = 1.0f;
        pk.laps = 0;
        if (mode == PM_RPT || mode == PM_ROLL) {
            pk.start = pk.w;
            pk.capt = 0;
            pk.len = mode == PM_ROLL ? e : len;
        } else if (mode == PM_REV || mode == PM_OCTDN || mode == PM_OCTUP) {
            pk.start = (pk.w + PUNCH_MAX - e) % PUNCH_MAX;
            pk.capt = pk.len = e;
            pk.speed = mode == PM_REV ? -1.0f : mode == PM_OCTDN ? 0.5f : 2.0f;
            pk.pos = mode == PM_REV ? (float)e - 1.0f : 0.0f;
        } else if (mode == PM_STOP) {
            pk.r = (float)pk.w;
            pk.sp = 1.0f;
            pk.dec = 1.0f / (fm_minf(p->bar_frames * 0.5f, 0.55f * SR));
        }
        pk.xf = 256u;
        pk.mode = mode;
    }
    if (mode == PM_RPT)
        pk.len = len;
    if (p->bar_pos >= 0.0f)              /* (the gate and the wobble on the beat, playing) */
        pk.gph = p->bar_pos * 16.0f;
    for (i = 0; i < n; i++) {
        float x0 = l[i], x1 = r[i], y0 = x0, y1 = x1;
        int looping = pk.mode != PM_LIVE && pk.mode != PM_STOP && pk.capt >= pk.len;
        if (looping) {                   /* a slice looped, at its speed, its edges faded (a gate) */
            float e = fm_minf(pk.pos, (float)pk.len - pk.pos) * (1.0f / (48.0f * fm_fabsf(pk.speed)));
            float g = fm_minf(1.0f, fm_maxf(0.0f, e));
            y0 = pk_rd(0, (float)pk.start + pk.pos) * g;
            y1 = pk_rd(1, (float)pk.start + pk.pos) * g;
            pk.pos += pk.speed;
            if (pk.pos >= (float)pk.len) {
                pk.pos -= (float)pk.len;
                if (pk.mode == PM_ROLL && ++pk.laps >= 2u && pk.len > (uint32_t)(p->bar_frames / 64.0f)) {
                    pk.len /= 2u;        /* ROLL: every two, half as long */
                    pk.laps = 0;
                }
            } else if (pk.pos < 0.0f)
                pk.pos += (float)pk.len;
        } else {                         /* recording: always, but while a slice loops */
            pk_buf[0][pk.w] = fx_q16(x0);
            pk_buf[1][pk.w] = fx_q16(x1);
            if (++pk.w >= PUNCH_MAX)
                pk.w = 0;
            if (pk.mode == PM_RPT || pk.mode == PM_ROLL) {
                pk.capt++;
                pk.pos = (float)pk.capt;
                if (pk.capt >= pk.len)
                    pk.pos = 0.0f;
            } else if (pk.mode == PM_STOP) {   /* the tape slowing: read behind the writing, slower and slower */
                float g = pk.sp < 0.25f ? pk.sp * 4.0f : 1.0f, lag = (float)pk.w - pk.r;
                if (lag < 0.0f)
                    lag += (float)PUNCH_MAX;
                if (lag > (float)(PUNCH_MAX - 4u))
                    pk.sp = 0.0f;
                y0 = pk_rd(0, pk.r) * g;
                y1 = pk_rd(1, pk.r) * g;
                pk.r += pk.sp;
                if (pk.r >= (float)PUNCH_MAX)
                    pk.r -= (float)PUNCH_MAX;
                pk.sp = pk.sp > pk.dec ? pk.sp - pk.dec : 0.0f;
            }
        }
        if (gate || pk.gate < 1.0f) {    /* GATE: open the first half of each 1/16 (2 ms edges) */
            float ph = pk.gph - fm_floorf(pk.gph), tg = !gate || ph < 0.5f ? 1.0f : 0.0f;
            pk.gate += (tg - pk.gate) * 0.012f;
            if (!gate && pk.gate > 0.999f)
                pk.gate = 1.0f;
            y0 *= pk.gate;
            y1 *= pk.gate;
        }
        pk.gph += g16;
        if (pk.xf) {                     /* (a crossfade from what it was playing) */
            float a = (float)pk.xf / 256.0f;
            if (pk.xf == 256u) {
                pk.xl = pk.ol;
                pk.xr = pk.or;
            }
            y0 = y0 * (1.0f - a) + pk.xl * a;
            y1 = y1 * (1.0f - a) + pk.xr * a;
            pk.xl *= 0.995f;
            pk.xr *= 0.995f;
            pk.xf--;
        }
        l[i] = pk.ol = y0;
        r[i] = pk.or = y1;
    }
    if (pk.gph > 4096.0f)
        pk.gph -= 4096.0f;
    /* the sweeps: closing while held (SWEEP's time), opening in 80 ms when let go; WOBBLE: a triangle each 1/8 */
    if (lp && pk_pr[PK_LP])              /* pressed: as far closed as the pad is pressed (30 ms behind it) */
        pk.lp += ((float)(pk_pr[PK_LP] - 1u) / 127.0f - pk.lp) * fm_minf(1.0f, dt / 0.03f);
    else
        pk.lp = lp ? fm_minf(1.0f, pk.lp + dt / p->sweep) : fm_maxf(0.0f, pk.lp - dt / 0.08f);
    if (hp && pk_pr[PK_HP])
        pk.hp += ((float)(pk_pr[PK_HP] - 1u) / 127.0f - pk.hp) * fm_minf(1.0f, dt / 0.03f);
    else
        pk.hp = hp ? fm_minf(1.0f, pk.hp + dt / p->sweep) : fm_maxf(0.0f, pk.hp - dt / 0.08f);
    if (pk.lp > 0.0f || pk.hp > 0.0f || wob) {
        float closed = pk.lp, hz;
        svf_c_t cl, ch;
        if (wob) {
            float t = pk.gph * 0.5f - fm_floorf(pk.gph * 0.5f);   /* (each 1/8: two 1/16s) */
            closed = fm_maxf(closed, 0.25f + 0.6f * (t < 0.5f ? t * 2.0f : 2.0f - t * 2.0f));
        }
        hz = 18000.0f * fm_exp2f(-closed * 6.9f);
        cl = svf_coef(svf_g(hz), p->reso);
        ch = svf_coef(svf_g(20.0f * fm_exp2f(pk.hp * 8.3f)), p->reso);
        for (i = 0; i < n; i++) {
            float a = l[i], b = r[i];
            if (closed > 0.0f) {
                a = svf_tick(&pk.f[0][0], a, &cl).lp;
                b = svf_tick(&pk.f[0][1], b, &cl).lp;
            }
            if (pk.hp > 0.0f) {
                a = svf_tick(&pk.f[1][0], a, &ch).hp;
                b = svf_tick(&pk.f[1][1], b, &ch).hp;
            }
            l[i] = a;
            r[i] = b;
        }
    } else
        memset(pk.f, 0, sizeof pk.f);
    if (cr) {                            /* the crush: the rate held, the bits stepped */
        float c = pk_pr[PK_CRUSH] ? (float)(pk_pr[PK_CRUSH] - 1u) / 127.0f : p->crush;   /* (pressed: as deep) */
        float qs = fm_exp2f(12.0f - c * 9.0f), qi = 1.0f / qs, step = fm_exp2f(-c * 4.0f);
        for (i = 0; i < n; i++) {
            pk.hph += step;
            if (pk.hph >= 1.0f) {
                pk.hph -= 1.0f;
                pk.held_l = fm_floorf(l[i] * qs + 0.5f) * qi;
                pk.held_r = fm_floorf(r[i] * qs + 0.5f) * qi;
            }
            l[i] = pk.held_l;
            r[i] = pk.held_r;
        }
    }
}
