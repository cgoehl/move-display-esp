#include "md_text.h"

#include <string.h>

#include "font6x10.h"
#include "md_render.h"

static void set_pixel(uint8_t *frame, int x, int y)
{
    if (x >= 0 && x < MD_SRC_W && y >= 0 && y < MD_SRC_H) {
        frame[(y >> 3) * MD_SRC_W + x] |= (uint8_t)(1u << (y & 7));
    }
}

static void draw_char(uint8_t *frame, int x, int y, char c)
{
    if (c < MD_FONT_FIRST || c > MD_FONT_LAST) {
        c = '?';
    }
    const uint8_t *g = md_font6x10[c - MD_FONT_FIRST];
    for (int r = 0; r < MD_FONT_H; r++) {
        for (int col = 0; col < MD_FONT_W; col++) {
            if (g[r] & (0x80 >> col)) {
                set_pixel(frame, x + col, y + r);
            }
        }
    }
}

void md_text_status(uint8_t frame[MD_FRAME_BYTES], const char *const *lines, int n)
{
    memset(frame, 0, MD_FRAME_BYTES);
    if (n > MD_TEXT_MAX_LINES) {
        n = MD_TEXT_MAX_LINES;
    }
    int top = (MD_SRC_H - n * 12) / 2;
    for (int i = 0; i < n; i++) {
        const char *s = lines[i] ? lines[i] : "";
        int len = (int)strlen(s);
        if (len > MD_TEXT_LINE_CHARS) {
            len = MD_TEXT_LINE_CHARS;
        }
        int x = (MD_SRC_W - len * MD_FONT_W) / 2;
        for (int k = 0; k < len; k++) {
            draw_char(frame, x + k * MD_FONT_W, top + i * 12, s[k]);
        }
    }
}

int md_text_line_at(int n, int y)
{
    if (n > MD_TEXT_MAX_LINES) {
        n = MD_TEXT_MAX_LINES;
    }
    int top = (MD_SRC_H - n * 12) / 2;
    if (n <= 0 || y < top || y >= top + n * 12) {
        return -1;
    }
    return (y - top) / 12;
}
