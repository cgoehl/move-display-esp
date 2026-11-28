/*
 * Brightness as seen (levels 1..100, the settings and the swipe) to light,
 * and light to backlight plus pixel dimming. The eye sees ratios, so light
 * is exponential in the level: the same factor (about 7 %) per step, from
 * MD_LIGHT_MIN of full at level 1 to full at 100. Tested on the PC.
 */
#ifndef MD_LIGHT_H
#define MD_LIGHT_H

#include <stdint.h>

#define MD_LIGHT_MIN 0.00125f /* level 1: 0.125 % of full */

/* 0..1 of full; level 0 (or less) is 0, off. */
float md_light_from_level(int level);

/*
 * For a board: the light as backlight (1/10000 of full, for a fine PWM)
 * and a colour scale (permille). The backlight carries it down to
 * `backlight_min` (where that panel's LED is still steady); below that the
 * backlight stays there and the colours dim instead.
 */
void md_light_split(float light, int backlight_min, int *backlight_permyriad, int *colour_permille);

/* 0xRRGGBB with every channel scaled by permille (0..1000), rounded. */
uint32_t md_rgb_scale(uint32_t rgb, int permille);

#endif
