/*
 * Touch for the backlight: a task that polls the touch controller and turns
 * md_gesture's events into display_* calls (docs/CONCEPT.md, "Touch").
 */
#pragma once

#include "md_cfg.h"

/* After hal_display_init. Without a touch controller it logs and returns. */
void touch_start(const struct md_cfg *cfg);
