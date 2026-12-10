/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine PULSE: the app's half of the contract with fm1-base (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "IDMACHINE PULSE"
#define APP_SPLASH_RGB RGB(5, 6, 7)
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_CANVAS_PX (240u * 96u)       /* the screen drawn in bands of 96 rows (core/ui.c UI_BAND) */
#define APP_USB_HOST_NAME                /* PADS (0.20): the controller named on GLO MIDI */
#define APP_TOUCH                        /* velocity from the keys (lib/touch.h) */

#define NSONG 8                          /* the song slots (0.16), each up to SONG_PARTS objects */
#define SONG_PARTS 3
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_V08_A, OBJ_V08_B, OBJ_V08_C, OBJ_V08_D,   /* keep the numbering */
       OBJ_V09_0, OBJ_V09_1, OBJ_V09_2, OBJ_V09_3, OBJ_V09_4, OBJ_V09_5, OBJ_V09_6, OBJ_V09_7,
       OBJ_PAT_0, OBJ_PAT_LAST = OBJ_PAT_0 + 15, OBJ_SONG_0, OBJ_SONG_LAST = OBJ_SONG_0 + NSONG * SONG_PARTS - 1,
       OBJ_NOBJ };
/* the patterns, one an object (A1 .. D4). OBJ_V08_*, OBJ_V09_*: 0.8's and 0.9's, no longer read (0.16: their area
 * the songs' pool; their entries a spare pair, never written; 0.25: OBJ_V08_A, the spare pair, the song's PUNCH
 * track, OBJ_SPK). The songs: pooled, 28 sectors from 0xC0000 */
#define OBJ_SPK OBJ_V08_A
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xE5000u, 0xE5000u, 0xE5000u, 0xE5000u, \
                       0xE5000u, 0xE5000u, 0xE5000u, 0xE5000u, 0xE5000u, 0xE5000u, 0xE5000u, 0xE5000u, \
                       0xA0000u, 0xA2000u, 0xA4000u, 0xA6000u, 0xA8000u, 0xAA000u, 0xAC000u, 0xAE000u, \
                       0xB0000u, 0xB2000u, 0xB4000u, 0xB6000u, 0xB8000u, 0xBA000u, 0xBC000u, 0xBE000u, \
                       0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, \
                       0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, \
                       0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u, 0xC0000u}
#define APP_STORE_POOL
#define APP_STORE_POOL_BASE 0xC0000u
#define APP_STORE_POOL_N 28u
#define APP_STORE_POOL_OLD 28u
#define APP_STORE_POOL_OBJ0 OBJ_SONG_0
#define APP_STORE_POOL_OBJN (NSONG * SONG_PARTS)

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
