/* IDMachine PULSE: the FX bus (0.13). Every track sends into a tape-ish delay and a plate-ish reverb; their returns
 * go into the mix before the master filter (ORBITS' FILTER sweeps them too). Both run at half the rate (22 kHz): half
 * the work, half the memory, and a darker, older sound that suits them. The delay is two int16 lines (ping-pong by
 * SPREAD, a low-pass and a soft clip in the feedback, its time glides like tape when changed); the reverb a 4-line
 * feedback delay network after three diffusers, each line damped. Asleep when nothing is sent and its tails are gone.
 *
 * Copyright (C) 2026 Mike Podolak. MIT. */

#define FX_SR (SR * 0.5f)
#define FX_SLEEP ((uint32_t)(SR * 1.6f))  /* quiet this long (past the longest delay): asleep */
#define FX_DLY_MAX 26460u                /* 1.2 s at 22 kHz, each side */
#define FX_DLY_Q 16384.0f                /* int16 at x 1/2 of full scale: headroom for the feedback */
static int16_t fx_dly[2][FX_DLY_MAX] PLAT_POOL;

/* the reverb: four lines (70..118 ms at SIZE full, primes), three diffusers ahead of them */
static const uint16_t FX_RV_LEN[4] = {1559, 1867, 2207, 2593};
static const uint16_t FX_AP_LEN[3] = {142, 107, 379};
#define FX_RV_TOTAL (1559u + 1867u + 2207u + 2593u)
#define FX_AP_TOTAL (142u + 107u + 379u)
static float fx_rv[FX_RV_TOTAL] PLAT_POOL;
static float fx_ap[FX_AP_TOTAL] PLAT_POOL;

/* the delay times, in bars: 1/32 .. 1/2, straight, triplet (T), dotted (D) */
#define NFXTIME 11
static const float FX_TIME_BARS[NFXTIME] = {1.0f / 32.0f, 1.0f / 24.0f, 1.0f / 16.0f, 1.0f / 12.0f, 3.0f / 32.0f,
                                            1.0f / 8.0f,  1.0f / 6.0f,  3.0f / 16.0f, 1.0f / 4.0f,  3.0f / 8.0f,
                                            1.0f / 2.0f};
static const char *const FX_TIME_NAME[NFXTIME] = {"1/32", "1/16T", "1/16", "1/8T", "1/16D", "1/8",
                                                  "1/4T", "1/8D",  "1/4",  "1/4D", "1/2"};

static float fx_snd_d[APP_BLOCK], fx_snd_r[APP_BLOCK];   /* what the tracks send this block (mono) */
static uint8_t fx_sent;                 /* a track (or PUNCH) sent into the bus this block */

typedef struct {                         /* what the bus is set to: from the settings, once a block */
    float dly_frames, fb, tone, spread, size, decay, damp, d2r;
} fx_par_t;

static struct {
    uint32_t dw, rw[4], aw[3], ph, quiet;
    float dpos, dlp[2], dhp[2];          /* the delay: its length now (glides), its feedback's tone */
    float rlp[4], rsize;                 /* the reverb: each line's damping, its size now (glides) */
    float acc_d, acc_r, y0[2], y1[2];    /* half rate: the pair summed; the last two outputs (interpolated) */
    float peak;                          /* its return's level, for the screen */
} fxb;

static float fx_rd_dly(uint32_t ch, float back)   /* a side's line, back frames ago (linear between two) */
{
    float p = (float)fxb.dw - back;
    int32_t i;
    float f, a, b;
    while (p < 0.0f)
        p += (float)FX_DLY_MAX;
    i = (int32_t)p;
    f = p - (float)i;
    a = (float)fx_dly[ch][i];
    b = (float)fx_dly[ch][(uint32_t)(i + 1) % FX_DLY_MAX];
    return (a + (b - a) * f) * (1.0f / FX_DLY_Q);
}

static int16_t fx_q16(float x)
{
    x *= FX_DLY_Q;
    return (int16_t)(x > 32767.0f ? 32767 : x < -32767.0f ? -32767 : (int32_t)x);
}

static float fx_soft(float x)            /* a soft clip (tanh's Pade, flat past 3): the feedback can't run away */
{
    x = x > 3.0f ? 3.0f : x < -3.0f ? -3.0f : x;
    return x * (27.0f + x * x) / (27.0f + 9.0f * x * x);
}

/* one half-rate frame: the delay's and the reverb's returns from what was sent */
static void fx_frame(const fx_par_t *p, float xd, float xr, float *yl, float *yr, const float g[4])
{
    float rl, rr, fl, fr, il, ir, in, o[4], a, b, c, d, h[4];
    uint32_t i, base = 0;
    /* the delay */
    fxb.dpos += (p->dly_frames - fxb.dpos) * 0.0006f;
    rl = fx_rd_dly(0, fxb.dpos);
    rr = fx_rd_dly(1, fxb.dpos);
    fxb.dlp[0] += (rl - fxb.dlp[0]) * p->tone;
    fxb.dlp[1] += (rr - fxb.dlp[1]) * p->tone;
    fxb.dhp[0] += (fxb.dlp[0] - fxb.dhp[0]) * 0.02f;   /* (the lows out of the feedback: ~70 Hz) */
    fxb.dhp[1] += (fxb.dlp[1] - fxb.dhp[1]) * 0.02f;
    fl = fx_soft(fxb.dlp[0] - fxb.dhp[0]);
    fr = fx_soft(fxb.dlp[1] - fxb.dhp[1]);
    il = xd + p->fb * (p->spread * fr + (1.0f - p->spread) * fl);
    ir = xd * (1.0f - p->spread) + p->fb * (p->spread * fl + (1.0f - p->spread) * fr);
    fx_dly[0][fxb.dw] = fx_q16(il);
    fx_dly[1][fxb.dw] = fx_q16(ir);
    if (++fxb.dw >= FX_DLY_MAX)
        fxb.dw = 0;
    /* the reverb: diffused, into four damped lines mixed by a Hadamard matrix */
    in = xr + (rl + rr) * 0.5f * p->d2r;
    for (i = 0; i < 3u; i++) {
        float *ap = fx_ap + base, v = ap[fxb.aw[i]], w = in + 0.6f * v;
        ap[fxb.aw[i]] = w;
        in = v - 0.6f * w;
        if (++fxb.aw[i] >= FX_AP_LEN[i])
            fxb.aw[i] = 0;
        base += FX_AP_LEN[i];
    }
    fxb.rsize += (p->size - fxb.rsize) * 0.0004f;
    base = 0;
    for (i = 0; i < 4u; i++) {
        uint32_t len = FX_RV_LEN[i], back = (uint32_t)((float)len * fxb.rsize), at;
        if (back < 8u)
            back = 8u;
        at = fxb.rw[i] >= back ? fxb.rw[i] - back : fxb.rw[i] + len - back;
        o[i] = fx_rv[base + at];
        fxb.rlp[i] += (o[i] - fxb.rlp[i]) * p->damp;
        base += len;
    }
    a = fxb.rlp[0] + fxb.rlp[1];
    b = fxb.rlp[0] - fxb.rlp[1];
    c = fxb.rlp[2] + fxb.rlp[3];
    d = fxb.rlp[2] - fxb.rlp[3];
    h[0] = (a + c) * 0.5f;
    h[1] = (b + d) * 0.5f;
    h[2] = (a - c) * 0.5f;
    h[3] = (b - d) * 0.5f;
    base = 0;
    for (i = 0; i < 4u; i++) {
        fx_rv[base + fxb.rw[i]] = in + h[i] * g[i];
        if (++fxb.rw[i] >= FX_RV_LEN[i])
            fxb.rw[i] = 0;
        base += FX_RV_LEN[i];
    }
    *yl = rl + (fxb.rlp[0] + fxb.rlp[2]) * 0.7f;
    *yr = rr + (fxb.rlp[1] + fxb.rlp[3]) * 0.7f;
}

/* the block: the sends in, the returns added to l, r. n samples at the full rate */
static void fx_render(float *l, float *r, uint32_t n, const fx_par_t *p, int sending)
{
    uint32_t i, j;
    float g[4], pk = 0.0f;
    if (!sending && fxb.quiet >= FX_SLEEP) {   /* nothing sent, its tails gone: asleep (cleared, to wake clean) */
        if (fxb.quiet == FX_SLEEP) {
            memset(fx_dly, 0, sizeof fx_dly);
            memset(fx_rv, 0, sizeof fx_rv);
            memset(fx_ap, 0, sizeof fx_ap);
            fxb.dlp[0] = fxb.dlp[1] = fxb.dhp[0] = fxb.dhp[1] = 0.0f;
            fxb.y0[0] = fxb.y0[1] = fxb.y1[0] = fxb.y1[1] = 0.0f;
            for (j = 0; j < 4u; j++)
                fxb.rlp[j] = 0.0f;
            fxb.quiet++;
        }
        fxb.peak = 0.0f;
        fxb.dpos = p->dly_frames;
        fxb.rsize = p->size;
        return;
    }
    for (j = 0; j < 4u; j++)             /* each line's feedback for DECAY: -60 dB in decay seconds */
        g[j] = fm_exp2f(-9.97f * (float)FX_RV_LEN[j] * fxb.rsize / (p->decay * FX_SR));
    for (i = 0; i < n; i++) {
        fxb.acc_d += fx_snd_d[i];
        fxb.acc_r += fx_snd_r[i];
        if (fxb.ph) {                    /* a pair's end: one half-rate frame; out half a frame behind, linear */
            float yl, yr;
            fx_frame(p, fxb.acc_d * 0.5f, fxb.acc_r * 0.5f, &yl, &yr, g);
            fxb.acc_d = fxb.acc_r = 0.0f;
            fxb.y0[0] = fxb.y1[0];
            fxb.y0[1] = fxb.y1[1];
            fxb.y1[0] = yl;
            fxb.y1[1] = yr;
            l[i] += (fxb.y0[0] + yl) * 0.5f;
            r[i] += (fxb.y0[1] + yr) * 0.5f;
            yl = fm_fabsf(yl) > fm_fabsf(yr) ? fm_fabsf(yl) : fm_fabsf(yr);
            if (yl > pk)
                pk = yl;
        } else {
            l[i] += fxb.y1[0];
            r[i] += fxb.y1[1];
        }
        fxb.ph ^= 1u;
    }
    fxb.peak = pk > fxb.peak * 0.96f ? pk : fxb.peak * 0.96f;   /* (the screen's meter: falls slowly) */
    if (sending || pk > 0.0004f)
        fxb.quiet = 0;
    else if (fxb.quiet < FX_SLEEP)
        fxb.quiet = fxb.quiet + n < FX_SLEEP ? fxb.quiet + n : FX_SLEEP;
}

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
