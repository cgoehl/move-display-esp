/*
 * Touch gestures for the backlight (docs/CONCEPT.md, "Touch"): a vertical
 * swipe sets the brightness, a double tap switches the backlight off and
 * on. Fed with one touch point per poll in the HAL's normalised space (the
 * picture as seen, x -1 left .. 1 right, y -1 bottom .. 1 top). No I/O;
 * tested on the PC.
 */
#ifndef MD_GESTURE_H
#define MD_GESTURE_H

#include <stdint.h>

#define MD_G_SLOP 0.06f       /* movement that is not a tap (3 % of an axis) */
#define MD_G_FULL_SCALE 1.5f  /* vertical travel for levels 1..100 (3/4 of the height) */
#define MD_G_MIN_LEVEL 1      /* a swipe never goes fully dark */
#define MD_G_TAP_MAX_MS 250   /* press shorter than this is a tap */
#define MD_G_DOUBLE_TAP_MS 400 /* second tap must start within this */

enum md_g_event {
    MD_G_NONE,
    MD_G_TOUCH,  /* a finger came down: activity (wakes a dimmed backlight) */
    MD_G_LEVEL,  /* set the brightness to *level */
    MD_G_TOGGLE, /* double tap: backlight off, or back on */
};

struct md_gesture {
    int down;
    int swiping;   /* vertical swipe recognised */
    int moved;     /* beyond the slop: not a tap */
    float x0, y0;  /* where the finger came down (y0: where the swipe began) */
    uint64_t t0;
    int level0;    /* brightness when the swipe began */
    int last_level;
    int tap_pending;
    uint64_t tap_up_ms; /* end of the first tap */
};

void md_gesture_init(struct md_gesture *g);

/*
 * One poll: pressed, and if so where. `level` is the brightness now
 * (1..100). Returns what to do; for MD_G_LEVEL *level_out is the new level.
 */
enum md_g_event md_gesture_update(struct md_gesture *g, int pressed, float x, float y, uint64_t now_ms, int level,
                                  int *level_out);

#endif
