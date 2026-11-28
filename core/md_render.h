/*
 * 128x64 page-layout frame -> the Tab5's portrait RGB565 panel buffer,
 * shown landscape: scaled by the largest integer that fits (10, giving
 * 1280x640), nearest neighbour, centred, background bars above and below.
 * docs/CONCEPT.md, "Picture".
 */
#ifndef MD_RENDER_H
#define MD_RENDER_H

#include <stdint.h>

#include "protocol.h"

#define MD_SRC_W 128
#define MD_SRC_H 64

/* The panel as it scans: portrait. */
#define MD_PANEL_W 720
#define MD_PANEL_H 1280

/* The picture as seen: landscape. */
#define MD_VIEW_W MD_PANEL_H
#define MD_VIEW_H MD_PANEL_W

#define MD_SCALE_X (MD_VIEW_W / MD_SRC_W)
#define MD_SCALE_Y (MD_VIEW_H / MD_SRC_H)
#define MD_SCALE (MD_SCALE_X < MD_SCALE_Y ? MD_SCALE_X : MD_SCALE_Y)
#define MD_IMG_X0 ((MD_VIEW_W - MD_SRC_W * MD_SCALE) / 2)
#define MD_IMG_Y0 ((MD_VIEW_H - MD_SRC_H * MD_SCALE) / 2)

_Static_assert(MD_SCALE == 10, "128x64 scales by 10 on 1280x720");
_Static_assert(MD_IMG_X0 == 0 && MD_IMG_Y0 == 40, "1280x640, 40 px bars");

static inline uint16_t md_rgb565(uint32_t rgb)
{
    return (uint16_t)(((rgb >> 8) & 0xf800) | ((rgb >> 5) & 0x07e0) | ((rgb >> 3) & 0x001f));
}

/* Pixel (x, y) of a page-layout frame (PROTOCOL.md, FRAME payload). */
static inline int md_src_pixel(const uint8_t *px, int x, int y)
{
    return (px[(y >> 3) * MD_SRC_W + x] >> (y & 7)) & 1;
}

/*
 * Fills `panel` (MD_PANEL_W * MD_PANEL_H pixels, row-major as scanned).
 * rotation 0 or 180. `row` is scratch space for one panel row, ideally in
 * internal RAM (each row is computed once per source column and copied).
 */
void md_render(const uint8_t pixels[MD_FRAME_BYTES], uint16_t *panel, int rotation, uint16_t fg,
               uint16_t bg, uint16_t row[MD_PANEL_W]);

/* A panel point (pixels, portrait 720x1280) to the picture as seen, for
 * rotation 0 or 180: md_render's mapping inverted, in view pixels. */
void md_render_view_from_panel(int px, int py, int rotation, int *vx, int *vy);

#endif
