/*
 * Touch gestures for the backlight (docs/CONCEPT.md, "Touch"): a vertical
 * swipe sets the brightness, a double tap switches the backlight off and
 * on. Fed with one touch point per poll, in view coordinates (the landscape
 * picture as seen, 1280x720, origin top left). No I/O; tested on the PC.
 */
#ifndef MD_GESTURE_H
#define MD_GESTURE_H

#include <stdint.h>

#define MD_G_SLOP_PX 24           /* movement that is not a tap */
#define MD_G_FULL_SCALE_PX 540    /* swipe distance for 0..100 % */
#define MD_G_MIN_LEVEL 1          /* a swipe never goes fully dark */
#define MD_G_TAP_MAX_MS 250       /* press shorter than this is a tap */
#define MD_G_DOUBLE_TAP_MS 400    /* second tap must start within this */

enum md_g_event {
    MD_G_NONE,
    MD_G_TOUCH,  /* a finger came down: activity (wakes a dimmed backlight) */
    MD_G_LEVEL,  /* set the brightness to *level */
    MD_G_TOGGLE, /* double tap: backlight off, or back on */
};

struct md_gesture {
    int down;
    int swiping;    /* vertical swipe recognised */
    int moved;      /* beyond the slop: not a tap */
    int x0, y0;     /* where the finger came down */
    uint64_t t0;
    int level0;     /* brightness when the swipe began */
    int last_level;
    int tap_pending;
    uint64_t tap_up_ms; /* end of the first tap */
};

void md_gesture_init(struct md_gesture *g);

/*
 * One poll: pressed, and if so where (view coordinates). `level` is the
 * brightness now (1..100). Returns what to do; for MD_G_LEVEL *level_out
 * is the new brightness.
 */
enum md_g_event md_gesture_update(struct md_gesture *g, int pressed, int x, int y, uint64_t now_ms, int level,
                                  int *level_out);

/*
 * Brightness as seen, 1..100 (0 = off), to light. The eye sees ratios, so
 * the light is exponential in the level: every step is the same factor
 * (about 7 %), from MD_LIGHT_MIN_PPM of full at 1 to full at 100. The
 * backlight (in 1/10000, for the 12-bit PWM) carries it down to
 * MD_LIGHT_BACKLIGHT_MIN; below that the picture's colours dim instead.
 */
#define MD_LIGHT_BACKLIGHT_MIN 50 /* 0.5 % */
#define MD_LIGHT_MIN_PPM 1250     /* level 1: 0.125 % (0.5 % backlight x 25 % colour) */
void md_light_split(int level, int *backlight_permyriad, int *colour_permille);

/* 0xRRGGBB with every channel scaled by permille (0..1000), rounded. */
uint32_t md_rgb_scale(uint32_t rgb, int permille);

/* A touch point in panel pixels (portrait 720x1280, as the controllers
 * report it) to view coordinates, for rotation 0 or 180 (md_render's
 * mapping, inverted). */
void md_view_from_panel(int px, int py, int rotation, int *vx, int *vy);

#endif
