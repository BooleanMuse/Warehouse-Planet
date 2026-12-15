/* SPDX-License-Identifier: MPL-2.0
 * WAREHOUSE PLANET: a sound-design firmware for the M-VAVE FM-1, on fm1-base.
 * This header is the app's half of the contract with the platform (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "WAREHOUSE PLANET"
#define APP_SPLASH_RGB RGB(120, 255, 80)
#define APP_SPLASH                       /* the boot screen: WAREHOUSE PLANET's title (app_splash) */
void app_splash(void);
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_TOUCH                        /* velocity and pressure from the keys (lib/touch.h) */

/* the store: the settings, the panel calibration (the platform's), the bank of sounds */
enum { OBJ_PROJECT, OBJ_PANEL, OBJ_BANK0, OBJ_BANK1, OBJ_BANK2, OBJ_BANK3, OBJ_SONG, OBJ_SCN0, OBJ_SCN1, OBJ_NOBJ };
#define NBANKOBJ 4                       /* the bank: 4 objects of 8 sounds */
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xD0000u, 0xD2000u, 0xD4000u, 0xD6000u, 0xD8000u, 0xDA000u, 0xDE000u}

#ifndef APP_VERSION                      /* a release build sets it (tools/build.py --release) */
#define APP_VERSION "0.5.0"
#endif
/* the companion (fm1.toml companion = true; companion.h, the Warehouser Companion app): its tags, the store's objects
 * a computer keeps as files, then files of its own (the tracks' sounds, recipes, songs, samples, mascots) */
#define APP_COMPANION_EXTRAS "editor=warehouser/1;sound=368;tracks=4;roles=18;nodes=24"
#define APP_FILE_OBJS {{OBJ_PROJECT, PLAT_FK_PROJECT, PLAT_FF_READ | PLAT_FF_WRITE, "project.wprj"}, \
                       {OBJ_BANK0, PLAT_FK_BANK, PLAT_FF_READ | PLAT_FF_WRITE | PLAT_FF_DELETE, "bank1.wbank"}, \
                       {OBJ_BANK1, PLAT_FK_BANK, PLAT_FF_READ | PLAT_FF_WRITE | PLAT_FF_DELETE, "bank2.wbank"}, \
                       {OBJ_BANK2, PLAT_FK_BANK, PLAT_FF_READ | PLAT_FF_WRITE | PLAT_FF_DELETE, "bank3.wbank"}, \
                       {OBJ_BANK3, PLAT_FK_BANK, PLAT_FF_READ | PLAT_FF_WRITE | PLAT_FF_DELETE, "bank4.wbank"}, \
                       {OBJ_SONG, PLAT_FK_PATTERN, PLAT_FF_READ | PLAT_FF_WRITE | PLAT_FF_DELETE, "song.wform"}, \
                       {OBJ_SCN0, PLAT_FK_PATTERN, PLAT_FF_READ | PLAT_FF_WRITE | PLAT_FF_DELETE, "scenes1.wscn"}, \
                       {OBJ_SCN1, PLAT_FK_PATTERN, PLAT_FF_READ | PLAT_FF_WRITE | PLAT_FF_DELETE, "scenes2.wscn"}}
#define APP_FILE_OBJ_MAX 3840u            /* the largest object: a bank (8 sounds) */
void app_file_changed(uint32_t obj);
#define APP_FILES
int app_file(uint32_t i, plat_file_info_t *f);
int app_file_read(uint32_t i, uint32_t off, uint8_t *dst, uint32_t n);
int app_file_begin(uint32_t i, uint32_t size);
int app_file_write(uint32_t i, uint32_t off, const uint8_t *src, uint32_t n);
int app_file_commit(uint32_t i, uint32_t size, uint32_t crc);
int app_file_delete(uint32_t i);
int app_file_busy(void);

/* the contract: the platform calls these */
void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

/* the host simulator's checks (host/plat_host.c "expect") */
#define APP_HOST_EXPECT
#define APP_BATTERY_RAW                  /* the battery's reading and the charger: BATTERY on screen */
int app_expect(const char *what, int *got);
