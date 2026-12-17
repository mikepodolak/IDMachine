/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Mike Podolak */
/* IDMachine SCAPE: the app's half of the contract with fm1-base (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "IDMACHINE SCAPE"
#define APP_SPLASH_RGB RGB(5, 6, 7)
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_CANVAS_PX (240u * 96u)       /* the screen drawn in bands of 96 rows (core/ui.c UI_BAND) */
#define APP_TOUCH                        /* velocity from the keys (lib/touch.h) */

enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_PAT_0, OBJ_PAT_LAST = OBJ_PAT_0 + 15, OBJ_GEN, OBJ_NOBJ };   /* the patterns A1 .. D4; GEN, CHANCE */
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xA0000u, 0xA2000u, 0xA4000u, 0xA6000u, 0xA8000u, 0xAA000u, 0xAC000u, 0xAE000u, 0xB0000u, 0xB2000u, 0xB4000u, 0xB6000u, 0xB8000u, 0xBA000u, 0xBC000u, 0xBE000u, 0xC0000u}

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
