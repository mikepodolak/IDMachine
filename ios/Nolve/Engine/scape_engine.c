/* SCAPE's engine inside Nolve (build step 1).
 *
 * fm1-base's host build of an app (base/host/plat_host.c, through base/host/rfm1.c, the embedding RemoteFM1 uses)
 * compiled straight into the app: SCAPE's code exactly as the FM-1 and the simulator run it. This one translation
 * unit holds the whole app, so the nv_* functions below can reach SCAPE's own state; scape/dsp/voice.c is compiled
 * beside it (its -O2 unit). The FM-1's panel stays inside: the new interface talks to the engine through nv_*, not
 * through simulated buttons, except where a key press is the honest way to play a note.
 *
 * Threads: nv_render runs on the audio thread and is the only caller of the engine. Everything else posts a command
 * (a small single-producer queue) that nv_render carries out before the next block, or reads a snapshot. */
#include "rfm1_info.h"
#include "rfm1.c"
#include "nolve_engine.h"
#include <stdatomic.h>

#define NV_SR 44100u
#define NV_FRAME_MS 250u                /* the app's frame (its screen, its slower work) every 250 ms: no one sees the
                                         * FM-1's screen here, so it is drawn seldom; input runs every millisecond */

/* ------------------------------------------------------------------ commands --- */
enum { NV_PLAY = 1, NV_DEMO, NV_NOTE_ON, NV_NOTE_OFF, NV_TRACK };
typedef struct { int32_t op, arg; } nv_cmd_t;
#define NV_NCMD 64u
static nv_cmd_t nv_q[NV_NCMD];
static _Atomic uint32_t nv_qw, nv_qr;
static atomic_flag nv_qlock = ATOMIC_FLAG_INIT;   /* (posts from several threads take turns; the audio thread never waits) */

static void nv_post(int32_t op, int32_t arg)
{
    while (atomic_flag_test_and_set_explicit(&nv_qlock, memory_order_acquire))
        ;
    uint32_t w = atomic_load_explicit(&nv_qw, memory_order_relaxed);
    if (w - atomic_load_explicit(&nv_qr, memory_order_acquire) < NV_NCMD) {
        nv_q[w % NV_NCMD] = (nv_cmd_t){op, arg};
        atomic_store_explicit(&nv_qw, w + 1u, memory_order_release);
    }
    atomic_flag_clear_explicit(&nv_qlock, memory_order_release);
}

static uint32_t nv_scene_now;
static uint32_t nv_keys_down;           /* the panel keys the audition holds */

static void nv_do_demo(uint32_t n)      /* as GLO SONGS loads a demo (songs_key) */
{
    uint32_t was = playing;
    if (n >= NSCENE)
        return;
    app_panic();
    idm_scene(n);
    set.song_at = (uint8_t)n;
    undo_reset = 1;
    if (was) {
        idm_play_from_top();
        playing = 1;
    }
    set_dirty = 1;
    nv_scene_now = n;
}

static uint32_t nv_white_key(int32_t w)  /* a white key, 0 the lowest, as the panel numbers them */
{
    return HOST_WHITE_K[(uint32_t)(w < 0 ? 0 : w > 15 ? 15 : w)];
}

static void nv_pump(void)               /* the audio thread: the posted commands, in order */
{
    uint32_t r = atomic_load_explicit(&nv_qr, memory_order_relaxed);
    while (r != atomic_load_explicit(&nv_qw, memory_order_acquire)) {
        nv_cmd_t c = nv_q[r % NV_NCMD];
        r++;
        switch (c.op) {
        case NV_PLAY:
            if ((c.arg != 0) != (playing != 0))
                rf_panel.buttons_tap |= 1u << RF_BTN_ID[10];   /* PLAY, as the panel presses it */
            break;
        case NV_DEMO:
            nv_do_demo((uint32_t)c.arg);
            break;
        case NV_NOTE_ON: {
            uint32_t k = nv_white_key(c.arg);
            rf_panel.key_vel[k] = 100;
            rf_panel.keys |= 1u << k;
            nv_keys_down |= 1u << k;
            break;
        }
        case NV_NOTE_OFF: {
            uint32_t k = nv_white_key(c.arg);
            rf_panel.keys &= ~(1u << k);
            nv_keys_down &= ~(1u << k);
            break;
        }
        case NV_TRACK:
            if (c.arg >= 0 && c.arg < NTRACK)
                set.sel = (uint8_t)c.arg;
            break;
        }
    }
    atomic_store_explicit(&nv_qr, r, memory_order_release);
}

void nv_play(int on) { nv_post(NV_PLAY, on); }
void nv_load_demo(int n) { nv_post(NV_DEMO, n); }
void nv_note(int degree, int on) { nv_post(on ? NV_NOTE_ON : NV_NOTE_OFF, degree); }
void nv_select_track(int t) { nv_post(NV_TRACK, t); }

/* ------------------------------------------------------------------ lifetime --- */
static _Atomic int nv_ready;
static uint32_t nv_ms;
static double nv_ms_frac;

void nv_boot(const uint8_t *saved, uint32_t saved_len)
{
    if (saved && saved_len) {
        rf_flash_stage(saved, saved_len);
        rf_options(RF_STAGED, 0, 1, 1);
    } else
        rf_options(0, 1, 1, 1);
    rf_panel.master = 1023;              /* MASTER up: the phone's own volume does the rest */
    rf_init(0);
    nv_scene_now = set.song_at < NSCENE ? set.song_at : set.scene;
    atomic_store(&nv_ready, 1);
}

static uint32_t nv_saved_at;          /* rf_flash_dirty's count at the last nv_saved */

const uint8_t *nv_saved(uint32_t *len)
{
    rf_flash_sync();
    nv_saved_at = rf_flash_dirty();
    if (len)
        *len = RF_FLASH_SIZE;
    return rf_flash();
}

int nv_saved_dirty(void) { return rf_flash_dirty() != nv_saved_at; }

/* -------------------------------------------------------------------- render --- */
static int16_t nv_buf[2u * 512u];

void nv_render(float *left, float *right, uint32_t n)
{
    uint32_t done = 0;
    if (!atomic_load_explicit(&nv_ready, memory_order_acquire)) {
        memset(left, 0, n * sizeof *left);
        memset(right, 0, n * sizeof *right);
        return;
    }
    while (done < n) {
        uint32_t chunk = n - done > 512u ? 512u : n - done, k;
        nv_ms_frac += (double)chunk * 1000.0 / NV_SR;   /* the device's milliseconds this chunk covers */
        while (nv_ms_frac >= 1.0) {
            nv_ms_frac -= 1.0;
            nv_pump();
            rf_tick(++nv_ms);
            if (nv_ms % NV_FRAME_MS == 0u)
                rf_frame();
            else
                rf_idle();
        }
        rf_audio(nv_buf, chunk);
        for (k = 0; k < chunk; k++) {
            left[done + k] = (float)nv_buf[2u * k] * (1.0f / 32768.0f);
            right[done + k] = (float)nv_buf[2u * k + 1u] * (1.0f / 32768.0f);
        }
        done += chunk;
    }
}

/* --------------------------------------------------------------------- state --- */
void nv_state(nv_state_t *o)
{
    uint32_t s = playing && s16 ? s16 - 1u : 0u;  /* (s16 is the next 16th to play) */
    o->playing = playing ? 1 : 0;
    o->bpm = set.bpm;
    o->key = set.key;
    o->scale = set.scale;
    o->bar = (int32_t)(s / 16u) + 1;
    o->beat = (int32_t)(s % 16u / 4u) + 1;
    o->sixteenth = (int32_t)(s % 4u) + 1;
    o->scene = (int32_t)nv_scene_now;
    o->track = set.sel;
    o->cpu = (int32_t)cpu_pct;
}

int nv_demo_count(void) { return NSCENE; }
const char *nv_demo_name(int n) { return n >= 0 && n < NSCENE ? SCENE_NAME[n] : ""; }
const char *nv_scale_name(int s) { return s >= 0 && s < NSCALE ? SCALE_NAME[s] : ""; }
const char *nv_track_name(int t) { return t >= 0 && t < NTRACK ? FAM_NAME[set.trk[t].fam] : ""; }
