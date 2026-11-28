#include "md_gesture.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "md_render.h"

void md_gesture_init(struct md_gesture *g)
{
    memset(g, 0, sizeof *g);
    g->last_level = -1;
}

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

enum md_g_event md_gesture_update(struct md_gesture *g, int pressed, int x, int y, uint64_t now_ms, int level,
                                  int *level_out)
{
    if (g->tap_pending && now_ms > g->tap_up_ms + MD_G_DOUBLE_TAP_MS) {
        g->tap_pending = 0; /* a single tap: does nothing */
    }
    if (!pressed) {
        if (!g->down) {
            return MD_G_NONE;
        }
        g->down = 0;
        int tap = !g->moved && now_ms - g->t0 < MD_G_TAP_MAX_MS;
        if (!tap) {
            g->tap_pending = 0;
            return MD_G_NONE;
        }
        if (g->tap_pending) {
            g->tap_pending = 0;
            return MD_G_TOGGLE;
        }
        g->tap_pending = 1;
        g->tap_up_ms = now_ms;
        return MD_G_NONE;
    }
    if (!g->down) {
        g->down = 1;
        g->swiping = 0;
        g->moved = 0;
        g->x0 = x;
        g->y0 = y;
        g->t0 = now_ms;
        g->level0 = level;
        g->last_level = -1;
        return MD_G_TOUCH;
    }
    int dx = x - g->x0, dy = y - g->y0;
    if (!g->moved && (abs(dx) > MD_G_SLOP_PX || abs(dy) > MD_G_SLOP_PX)) {
        g->moved = 1;
        /* Mostly vertical: a brightness swipe. Sideways: nothing. */
        g->swiping = abs(dy) > abs(dx);
        /* Measured from here, so the slop does not jump the level. */
        g->y0 = y;
        g->last_level = g->level0;
        dy = 0;
    }
    if (!g->swiping) {
        return MD_G_NONE;
    }
    /* Up (smaller y) is brighter. */
    int l = clamp(g->level0 - dy * 100 / MD_G_FULL_SCALE_PX, MD_G_MIN_LEVEL, 100);
    if (l == g->last_level) {
        return MD_G_NONE;
    }
    g->last_level = l;
    *level_out = l;
    return MD_G_LEVEL;
}

void md_view_from_panel(int px, int py, int rotation, int *vx, int *vy)
{
    /* md_render: rotation 0: py = vx, px = 719 - vy;
     *            rotation 180: py = 1279 - vx, px = vy. */
    if (rotation == 180) {
        *vx = MD_PANEL_H - 1 - py;
        *vy = px;
    } else {
        *vx = py;
        *vy = MD_PANEL_W - 1 - px;
    }
}

void md_light_split(int level, int *backlight_permyriad, int *colour_permille)
{
    level = clamp(level, 0, 100);
    *colour_permille = 1000;
    if (level == 0) {
        *backlight_permyriad = 0;
        return;
    }
    /* Single precision: double pow() costs about 7 KB of flash. */
    float min = MD_LIGHT_MIN_PPM / 1e6f;
    float light = min * expf(-logf(min) * (float)(level - 1) / 99.0f); /* 0..1 of full */
    float bl_min = MD_LIGHT_BACKLIGHT_MIN / 1e4f;
    if (light >= bl_min) {
        *backlight_permyriad = (int)(light * 1e4f + 0.5f);
        return;
    }
    *backlight_permyriad = MD_LIGHT_BACKLIGHT_MIN;
    *colour_permille = (int)(light / bl_min * 1000.0f + 0.5f);
}

uint32_t md_rgb_scale(uint32_t rgb, int permille)
{
    permille = clamp(permille, 0, 1000);
    uint32_t out = 0;
    for (int shift = 0; shift <= 16; shift += 8) {
        uint32_t c = (rgb >> shift) & 0xff;
        out |= ((c * (uint32_t)permille + 500) / 1000) << shift;
    }
    return out;
}
