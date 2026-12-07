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
#define APP_TOUCH                        /* velocity from the keys (lib/touch.h) */

enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_PAT_A, OBJ_PAT_B, OBJ_PAT_C, OBJ_PAT_D, OBJ_NOBJ };   /* keep the numbering */
/* the patterns, a bank an object (0.7 kept A1..B4 and C1..D4 in OBJ_PAT_A's and OBJ_PAT_B's places) */
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xD0000u, 0xD2000u, 0xD4000u, 0xD6000u}

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
