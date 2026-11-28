#include "md_gesture.h"

#include <math.h>
#include <string.h>

void md_gesture_init(struct md_gesture *g, float swipe_x_min)
{
    memset(g, 0, sizeof *g);
    g->last_level = -1;
    g->swipe_x_min = swipe_x_min;
}

static int clamp(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

enum md_g_event md_gesture_update(struct md_gesture *g, int pressed, float x, float y, uint64_t now_ms, int level,
                                  int *level_out)
{
    /* No second tap came in time: a single tap, reported while idle. */
    int tap_expired = g->tap_pending && now_ms > g->tap_up_ms + MD_G_DOUBLE_TAP_MS;
    if (tap_expired && !pressed && !g->down) {
        g->tap_pending = 0;
        return MD_G_TAP;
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
            return MD_G_DOUBLE_TAP;
        }
        g->tap_pending = 1;
        g->tap_up_ms = now_ms;
        g->tap_x = g->x0;
        g->tap_y = g->y0;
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
        if (tap_expired) {
            /* The touch starts as usual; this poll reports the old tap. */
            g->tap_pending = 0;
            return MD_G_TAP;
        }
        return MD_G_TOUCH;
    }
    float dx = x - g->x0, dy = y - g->y0;
    if (!g->moved && (fabsf(dx) > MD_G_SLOP || fabsf(dy) > MD_G_SLOP)) {
        g->moved = 1;
        /* Mostly vertical, in the swipe area: a brightness swipe. */
        g->swiping = fabsf(dy) > fabsf(dx) && g->x0 >= g->swipe_x_min;
        /* Measured from here, so the slop does not jump the level. */
        g->y0 = y;
        g->last_level = g->level0;
        dy = 0;
    }
    if (!g->swiping) {
        return MD_G_NONE;
    }
    /* Up (larger y) is brighter. */
    int l = clamp(g->level0 + (int)lroundf(dy * 100.0f / MD_G_FULL_SCALE), MD_G_MIN_LEVEL, 100);
    if (l == g->last_level) {
        return MD_G_NONE;
    }
    g->last_level = l;
    *level_out = l;
    return MD_G_LEVEL;
}
