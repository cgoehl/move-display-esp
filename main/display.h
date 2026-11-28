/*
 * 128x64 frames (from the Move, or status screens) and the light, on top
 * of hal_display_*: status-screen de-duplication, the last frame (shown
 * again when the board's pixel dimming changes), brightness, dimming and
 * off. Frames from one task at a time (the mirror task).
 */
#pragma once

#include <stdint.h>

#include "md_cfg.h"
#include "protocol.h"

/* After hal_display_init; again once the settings are read. */
void display_init(const struct md_cfg *cfg);

/* Draws a frame in the page layout of PROTOCOL.md. */
void display_frame(const uint8_t frame[MD_FRAME_BYTES]);

/* Draws a status screen; skipped if it is the one already shown. */
void display_status(const char *const *lines, int n);

/* Mirror task, every loop: draws the last frame again if the board dimmed
 * the pixels for a new brightness (hal_display_set_light). */
void display_service(void);

/* The next display_status draws even if the text is the same. */
void display_forget_status(void);

/* Full or dimmed backlight (per cfg). Mirror task. */
void display_dim(int dimmed);

/* From the touch task; safe next to display_dim. Until reset only: the
 * settings file keeps the start values. */
int display_brightness(void);          /* the level a swipe starts from */
void display_set_brightness(int level); /* 1..100; also switches it back on */
void display_toggle_backlight(void);   /* off, or back on */
void display_wake(void);               /* a touch: undim for dim_after seconds */
