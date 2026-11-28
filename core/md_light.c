#include "md_light.h"

#include <math.h>

float md_light_from_level(int level)
{
    if (level <= 0) {
        return 0.0f;
    }
    if (level >= 100) {
        return 1.0f;
    }
    /* Single precision: double pow() costs about 7 KB of flash. */
    return MD_LIGHT_MIN * expf(-logf(MD_LIGHT_MIN) * (float)(level - 1) / 99.0f);
}

void md_light_split(float light, int backlight_min, int *backlight_permyriad, int *colour_permille)
{
    *colour_permille = 1000;
    if (light <= 0.0f) {
        *backlight_permyriad = 0;
        return;
    }
    if (light > 1.0f) {
        light = 1.0f;
    }
    float bl_min = (float)backlight_min / 1e4f;
    if (light >= bl_min) {
        *backlight_permyriad = (int)(light * 1e4f + 0.5f);
        return;
    }
    *backlight_permyriad = backlight_min;
    *colour_permille = (int)(light / bl_min * 1000.0f + 0.5f);
}

uint32_t md_rgb_scale(uint32_t rgb, int permille)
{
    permille = permille < 0 ? 0 : permille > 1000 ? 1000 : permille;
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        uint32_t c = (rgb >> shift) & 0xff;
        out |= ((c * (uint32_t)permille + 500) / 1000) << shift;
    }
    return out;
}
