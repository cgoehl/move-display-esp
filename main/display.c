#include "display.h"

#include <string.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "md_gesture.h"
#include "md_render.h"
#include "md_text.h"

static const char *TAG = "display";

static board_panel_t *s_panel;
static struct md_cfg s_cfg;
static int s_back = 1; /* fb[0] is shown after init */
static volatile uint16_t s_fg, s_bg; /* now, after dimming */
static volatile int s_recolour;      /* colours changed: draw the last frame again */
static uint8_t s_last[MD_FRAME_BYTES];
static int s_have_last;
static uint16_t s_row[MD_PANEL_W]; /* internal RAM: copied 1280 times per frame */
static char s_status_key[MD_TEXT_MAX_LINES * (MD_TEXT_LINE_CHARS + 1) + 1];
/* Backlight: the mirror task dims, the touch task sets the level. */
static SemaphoreHandle_t s_light_lock;
static int s_dimmed;           /* the mirror task wants it dimmed */
static int s_level;            /* brightness, 1..100 */
static int s_off;              /* double tap: off */
static int64_t s_wake_until_us; /* a touch keeps it undimmed until then */
static int s_applied = -1;

/* The effective level as backlight and picture colours (md_light_split:
 * at the low end the pixels dim too). */
static void light_apply(void)
{
    int dimmed = s_dimmed && s_cfg.dim_after_s > 0 && esp_timer_get_time() >= s_wake_until_us;
    int v = s_off ? 0 : dimmed && s_cfg.dim_brightness < s_level ? s_cfg.dim_brightness : s_level;
    if (v == s_applied) {
        return;
    }
    s_applied = v;
    int backlight, colour;
    md_light_split(v, &backlight, &colour);
    board_backlight_set(backlight);
    uint16_t fg = md_rgb565(md_rgb_scale(s_cfg.fg, colour));
    uint16_t bg = md_rgb565(md_rgb_scale(s_cfg.bg, colour));
    if (fg != s_fg || bg != s_bg) {
        s_fg = fg;
        s_bg = bg;
        s_recolour = 1;
    }
}

void display_init(board_panel_t *panel, const struct md_cfg *cfg)
{
    if (!s_light_lock) {
        s_light_lock = xSemaphoreCreateMutex();
    }
    s_panel = panel;
    s_cfg = *cfg;
    s_fg = md_rgb565(cfg->fg);
    s_bg = md_rgb565(cfg->bg);
    xSemaphoreTake(s_light_lock, portMAX_DELAY);
    s_level = cfg->brightness;
    s_dimmed = 0;
    s_applied = -1;
    light_apply();
    xSemaphoreGive(s_light_lock);
}

static void render(const uint8_t frame[MD_FRAME_BYTES])
{
    s_recolour = 0;
    board_panel_wait_back();
    md_render(frame, s_panel->fb[s_back], s_cfg.rotation, s_fg, s_bg, s_row);
    board_panel_show(s_panel, s_back);
    s_back ^= 1;
}

void display_frame(const uint8_t frame[MD_FRAME_BYTES])
{
    memcpy(s_last, frame, MD_FRAME_BYTES);
    s_have_last = 1;
    render(s_last);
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

void display_service(void)
{
    if (s_recolour && s_have_last) {
        render(s_last); /* same picture or status text, new colours */
    }
}

void display_forget_status(void)
{
    s_status_key[0] = '\0';
}

void display_dim(int dimmed)
{
    xSemaphoreTake(s_light_lock, portMAX_DELAY);
    s_dimmed = dimmed;
    light_apply();
    xSemaphoreGive(s_light_lock);
}

int display_brightness(void)
{
    return s_level;
}

void display_set_brightness(int level)
{
    xSemaphoreTake(s_light_lock, portMAX_DELAY);
    s_level = level < 1 ? 1 : level > 100 ? 100 : level;
    s_off = 0;
    light_apply();
    xSemaphoreGive(s_light_lock);
}

void display_toggle_backlight(void)
{
    xSemaphoreTake(s_light_lock, portMAX_DELAY);
    s_off = !s_off;
    light_apply();
    xSemaphoreGive(s_light_lock);
    ESP_LOGI(TAG, "backlight %s", s_off ? "off" : "on");
}

void display_wake(void)
{
    xSemaphoreTake(s_light_lock, portMAX_DELAY);
    s_wake_until_us = esp_timer_get_time() + (int64_t)s_cfg.dim_after_s * 1000000;
    light_apply();
    xSemaphoreGive(s_light_lock);
}
