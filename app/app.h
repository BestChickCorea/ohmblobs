/* SPDX-License-Identifier: MPL-2.0 */
/* Ohmblobs: the app's half of the contract with fm1-base (base/include/plat.h, device/unity.c,
 * host/plat_host.c). A musical virtual pet that lives in the FM-1. */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "OHMBLOBS"
#ifndef APP_VERSION                      /* a release build passes its own (base/tools/build.py --release X.Y) */
#define APP_VERSION "0.21.1"
#endif
#define APP_SPLASH_RGB RGB(232, 168, 72) /* honey-amber tungsten */
#define APP_BLOCK 128u                   /* frames per audio block: 2.9 ms at 44.1 kHz */
#define APP_CANVAS_PX (240u * 40u)       /* the screen is drawn in six 240 x 40 strips (pet_gfx.h) */

/* the store: the pet (one 64-byte record, A/B sectors, CRC: storage.c) and the panel's calibration */
enum { OBJ_PET, OBJ_PANEL, OBJ_RECORDS, OBJ_NOBJ };   /* OBJ_RECORDS: yours (awards, bests, the hall of fame) */
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDE000u}

/* the theme packs' art: fm1-base's resource region (fm1.toml resources; tools/theme_pack.py makes it from themes/),
 * 32 sectors (128 KB) at the start of the data area */
#define APP_RES_BASE 0x97000u
#define APP_RES_SECTORS 32u             /* (128 KB: the built-in packs; the next 128 KB is the theme slot, app.c) */

/* backup and restore over USB (fm1.toml backup = true): the pet, all or nothing (the installer's "Back up first",
 * tools/fm1_backup.py) */
#define APP_BACKUP_OBJS {OBJ_PET, OBJ_RECORDS}
#define APP_BACKUP_MAGIC 0x31544753u    /* "SGT1", little-endian (a file tag: kept whatever the firmware is called) */
#define APP_BACKUP_VERSION 2u
#define APP_BACKUP_WHAT "replaces your pet and awards"
int app_backup_playing(void);
void app_backup_flush(void);
void app_backup_hold(int on);
void app_backup_restored(void);

#define APP_SYSEX                        /* the controls over USB, for a computer (remote.inc) */
int app_sysex(const uint8_t *p, uint32_t n);

/* the contract: the platform calls these */
void app_init(void);                     /* boot: the voice, then the saved pet (or an egg) */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);   /* audio interrupt */
void app_panic(void);                    /* silence now (before an update rewrites the flash) */
void app_ui_init(void);                  /* the first screen, after the splash */
void app_frame(void);                    /* the UI: input and a redraw, about 60 times a second */
void app_input_only(void);               /* between frames: input only */
void app_say(const char *a, const char *b);   /* a caption on the screen and to a screen reader */

/* the host simulator's checks (host/plat_host.c "expect") */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);

/* The companion services (fm1.toml companion = true; base/docs/COMPANION.md): a theme of your own, sent from a
 * computer (the Theme Studio page, or base/tools/fm1_companion.py put FILE mytheme.thm), kept in the data area as two
 * copies (plat_file_*). app.c */
#define APP_FILES
#define APP_COMPANION_EXTRAS "theme=1"
int app_file(uint32_t i, plat_file_info_t *f);
int app_file_read(uint32_t i, uint32_t off, uint8_t *dst, uint32_t n);
int app_file_begin(uint32_t i, uint32_t size);
int app_file_write(uint32_t i, uint32_t off, const uint8_t *src, uint32_t n);
int app_file_commit(uint32_t i, uint32_t size, uint32_t crc);
int app_file_delete(uint32_t i);
int app_file_busy(void);

