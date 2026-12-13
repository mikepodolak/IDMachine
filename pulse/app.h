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
#define OBJ_USER OBJ_V08_B                /* (0.37) the USER sounds: 32 kept sounds, at 0x9E000 (the data area's free start) */
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xE5000u, 0x9E000u, 0xE5000u, 0xE5000u, \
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

/* (0.34) backup and restore over USB (fm1.toml backup = true; the site's pulse/backup/ page): everything a song is
 * made of, in this order: the settings, the song's PUNCH track, the 16 patterns, the 8 song slots' parts */
#define APP_BACKUP_OBJS {OBJ_SETTINGS, OBJ_SPK,\
                         OBJ_PAT_0 + 0, OBJ_PAT_0 + 1, OBJ_PAT_0 + 2, OBJ_PAT_0 + 3, OBJ_PAT_0 + 4, OBJ_PAT_0 + 5, OBJ_PAT_0 + 6, OBJ_PAT_0 + 7,\
                         OBJ_PAT_0 + 8, OBJ_PAT_0 + 9, OBJ_PAT_0 + 10, OBJ_PAT_0 + 11, OBJ_PAT_0 + 12, OBJ_PAT_0 + 13, OBJ_PAT_0 + 14, OBJ_PAT_0 + 15,\
                         OBJ_SONG_0 + 0, OBJ_SONG_0 + 1, OBJ_SONG_0 + 2, OBJ_SONG_0 + 3, OBJ_SONG_0 + 4, OBJ_SONG_0 + 5, OBJ_SONG_0 + 6, OBJ_SONG_0 + 7, OBJ_SONG_0 + 8, OBJ_SONG_0 + 9, OBJ_SONG_0 + 10, OBJ_SONG_0 + 11,\
                         OBJ_SONG_0 + 12, OBJ_SONG_0 + 13, OBJ_SONG_0 + 14, OBJ_SONG_0 + 15, OBJ_SONG_0 + 16, OBJ_SONG_0 + 17, OBJ_SONG_0 + 18, OBJ_SONG_0 + 19, OBJ_SONG_0 + 20, OBJ_SONG_0 + 21, OBJ_SONG_0 + 22, OBJ_SONG_0 + 23, OBJ_USER}
#define APP_BACKUP_MAGIC 0x504D4449u      /* "IDMP" */
#define APP_BACKUP_VERSION 2                /* (0.37: the USER sounds at the end) */
#define APP_BACKUP_VERSION_MIN 1            /* (a 0.34 backup: everything but those) */
#define APP_BACKUP_WHAT "replaces all songs"
int app_backup_playing(void);           /* (the hooks, declared: the device's backup.c calls them first) */
void app_backup_flush(void);
void app_backup_hold(int on);
void app_backup_restored(void);

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
