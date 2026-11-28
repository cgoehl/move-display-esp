#include "md_render.h"

#include <string.h>

/*
 * Mapping, view (landscape, vx 0..1279, vy 0..719) to panel (portrait,
 * px 0..719, py 0..1279):
 *   rotation 0:   py = vx,        px = 719 - vy
 *   rotation 180: py = 1279 - vx, px = vy
 * So one panel row (fixed py) is one view column, and one view column
 * covers a single source column: the row is the same for MD_SCALE rows.
 */
void md_render(const uint8_t pixels[MD_FRAME_BYTES], uint16_t *panel, int rotation, uint16_t fg,
               uint16_t bg, uint16_t row[MD_PANEL_W])
{
    int prev_sx = -2;
    for (int py = 0; py < MD_PANEL_H; py++) {
        int vx = rotation == 180 ? MD_PANEL_H - 1 - py : py;
        int sx = vx < MD_IMG_X0 || vx >= MD_IMG_X0 + MD_SRC_W * MD_SCALE ? -1 : (vx - MD_IMG_X0) / MD_SCALE;
        if (sx != prev_sx) {
            for (int px = 0; px < MD_PANEL_W; px++) {
                int vy = rotation == 180 ? px : MD_PANEL_W - 1 - px;
                int in = sx >= 0 && vy >= MD_IMG_Y0 && vy < MD_IMG_Y0 + MD_SRC_H * MD_SCALE;
                row[px] = in && md_src_pixel(pixels, sx, (vy - MD_IMG_Y0) / MD_SCALE) ? fg : bg;
            }
            prev_sx = sx;
        }
        memcpy(panel + (size_t)py * MD_PANEL_W, row, MD_PANEL_W * sizeof row[0]);
    }
}

void md_render_view_from_panel(int px, int py, int rotation, int *vx, int *vy)
{
    /* rotation 0: py = vx, px = 719 - vy; rotation 180: py = 1279 - vx, px = vy. */
    if (rotation == 180) {
        *vx = MD_PANEL_H - 1 - py;
        *vy = px;
    } else {
        *vx = py;
        *vy = MD_PANEL_W - 1 - px;
    }
}
