/*
 * Tab5 hardware: system I2C and IO expanders, backlight, the MIPI-DSI panel
 * (ILI9881C or ST7123, detected), the SD card. Facts: docs/CONCEPT.md,
 * "Hardware".
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"
#include "esp_lcd_touch.h"
#include "esp_lcd_types.h"

/* I2C bus and both IO expanders: LCD and touch out of reset, C6 powered. */
esp_err_t board_init(void);

esp_err_t board_backlight_init(void);
/* 0..10000 (0.01 % steps; the PWM has 4096). */
void board_backlight_set(int permyriad);

typedef struct {
    esp_lcd_panel_handle_t panel;
    uint16_t *fb[2]; /* the driver's two framebuffers, 720x1280 RGB565 */
    const char *name;
} board_panel_t;

esp_err_t board_panel_init(board_panel_t *out);

/* The touch controller of the detected panel variant (call after
 * board_panel_init). Coordinates are panel pixels, 720x1280 portrait. */
esp_err_t board_touch_init(esp_lcd_touch_handle_t *out);

/* Shows fb[i] from the next refresh on. Returns at once. */
void board_panel_show(board_panel_t *p, int i);

/* Waits (at most one refresh) until the buffer not being shown is no
 * longer scanned, so it can be drawn into. Call before drawing. */
void board_panel_wait_back(void);

/*
 * Reads `name` from the SD card's root into buf (SPI mode, mounted and
 * released again). Returns the length, or -1 no card, -2 no file, -3 too
 * big or unreadable.
 */
int board_sd_read(const char *name, char *buf, size_t cap);

/*
 * Creates `name` in the card's root with `data`; never replaces a file.
 * Returns 0, or -1 no card, -2 the file exists, -3 write failed (nothing
 * left behind). Only for the ssh key files (docs/SSH_START.md).
 */
int board_sd_write_new(const char *name, const void *data, size_t len);
