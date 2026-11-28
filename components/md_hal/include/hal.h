/*
 * The board interface. Everything that differs between boards (panel,
 * backlight, touch controller, storage, bring-up) is behind these calls;
 * main/ is the same for every board. One implementation per board, in
 * boards/<board>/board/ (the component "board"), picked at build time:
 * scripts/build.sh <board>. See docs/CONCEPT.md, "Boards".
 *
 * Threads: hal_display_* from the mirror task only, except
 * hal_display_set_light (any task; main/display.c serialises it).
 * hal_touch_read from the touch task. hal_storage_* from one task at a
 * time.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "protocol.h"

/* Short board name, as in boards/: logs, the HELLO name
 * ("move-display-<name>") and the ssh key comment. */
const char *hal_board_name(void);

/* Power, buses, expanders: everything before the panel. */
esp_err_t hal_init(void);

/* ---- display ------------------------------------------------------------ */

/* Panel and backlight on (dark until the first hal_display_set_light).
 * rotation: 0 or 180, the picture as the board is held. */
esp_err_t hal_display_init(int rotation);

/* A different rotation (the settings file is read after the first status
 * screens). Takes effect with the next frame. */
void hal_display_set_rotation(int rotation);

/*
 * Draws a 128x64 frame (PROTOCOL.md page layout: the Move's raw pixels)
 * in fg/bg (0xRRGGBB), scaled to the panel as the board sees fit. Returns
 * when the frame is queued or shown; never tears if the board can help it.
 */
void hal_display_show(const uint8_t frame[MD_FRAME_BYTES], uint32_t fg, uint32_t bg);

/*
 * Light, 0..1 of the panel's full brightness (already mapped to "as seen"
 * by main/; 0 = off). The board splits it between backlight and pixel
 * dimming as its panel needs. Returns 1 if the pixels' colours changed:
 * the caller then shows the last frame again.
 */
int hal_display_set_light(float light);

/* ---- touch --------------------------------------------------------------- */

/* 1 if the board has a touch controller and it answered. */
int hal_touch_init(int rotation);

/*
 * One poll. 1 and the first touch point if pressed, relative to the
 * picture (the scaled 128x64 frame) as seen: x from -1 (left edge) to 1
 * (right edge), y from -1 (bottom) to 1 (top), each axis on its own.
 * Outside the picture (bars around it) the values go beyond -1..1. So a
 * tap at y maps to source row (1 - y) / 2 * 64 on every board.
 */
int hal_touch_read(float *x, float *y);

/* ---- storage (the settings and ssh files) -------------------------------- */

/* Reads `name` into buf. The length, or -1 no medium, -2 no such file,
 * -3 too big or unreadable. */
int hal_storage_read(const char *name, char *buf, size_t cap);

/* Creates `name` with `data`, never replacing a file. 0, or -1 no medium,
 * -2 exists, -3 write failed (nothing left behind). */
int hal_storage_write_new(const char *name, const void *data, size_t len);
