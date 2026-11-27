#include "display.h"

#include <string.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "md_render.h"
#include "md_text.h"

static const char *TAG = "display";

static board_panel_t *s_panel;
static struct md_cfg s_cfg;
static int s_back = 1; /* fb[0] is shown after init */
static uint16_t s_fg, s_bg;
static uint16_t s_row[MD_PANEL_W]; /* internal RAM: copied 1280 times per frame */
static char s_status_key[MD_TEXT_MAX_LINES * (MD_TEXT_LINE_CHARS + 1) + 1];
static int s_dimmed = -1;

void display_init(board_panel_t *panel, const struct md_cfg *cfg)
{
    s_panel = panel;
    s_cfg = *cfg;
    s_fg = md_rgb565(cfg->fg);
    s_bg = md_rgb565(cfg->bg);
    display_dim(0);
}

void display_frame(const uint8_t frame[MD_FRAME_BYTES])
{
    board_panel_wait_back();
    md_render(frame, s_panel->fb[s_back], s_cfg.rotation, s_fg, s_bg, s_row);
    board_panel_show(s_panel, s_back);
    s_back ^= 1;
    s_status_key[0] = '\0';
}

void display_status(const char *const *lines, int n)
{
    char key[sizeof s_status_key];
    size_t k = 0;
    for (int i = 0; i < n && i < MD_TEXT_MAX_LINES; i++) {
        const char *s = lines[i] ? lines[i] : "";
        size_t len = strnlen(s, MD_TEXT_LINE_CHARS);
        memcpy(key + k, s, len);
        k += len;
        key[k++] = '\n';
    }
    key[k] = '\0';
    if (k && !strcmp(key, s_status_key)) {
        return;
    }
    ESP_LOGI(TAG, "status: %s%s%s", lines[0] ? lines[0] : "", n > 1 ? " / " : "", n > 1 && lines[1] ? lines[1] : "");
    static uint8_t frame[MD_FRAME_BYTES];
    md_text_status(frame, lines, n);
    display_frame(frame);
    strcpy(s_status_key, key);
}

void display_forget_status(void)
{
    s_status_key[0] = '\0';
}

void display_dim(int dimmed)
{
    dimmed = dimmed && s_cfg.dim_after_s > 0;
    if (dimmed == s_dimmed) {
        return;
    }
    s_dimmed = dimmed;
    board_backlight_set(dimmed ? s_cfg.dim_brightness : s_cfg.brightness);
}
