#include "display.h"

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "hal.h"
#include "md_light.h"
#include "md_text.h"

static const char *TAG = "display";

static struct md_cfg s_cfg;
static volatile int s_recolour; /* the board's colours changed: show the last frame again */
static uint8_t s_last[MD_FRAME_BYTES];
static int s_have_last;
static char s_status_key[MD_TEXT_MAX_LINES * (MD_TEXT_LINE_CHARS + 1) + 1];
/* Light: the mirror task dims, the touch task sets the level. */
static SemaphoreHandle_t s_light_lock;
static int s_dimmed;            /* the mirror task wants it dimmed */
static int s_level;             /* brightness as seen, 1..100 */
static int s_off;               /* double tap: off */
static int64_t s_wake_until_us; /* a touch keeps it undimmed until then */
static int s_applied = -1;

/* The effective level, as light for the board (md_light: as seen). */
static void light_apply(void)
{
    int dimmed = s_dimmed && s_cfg.dim_after_s > 0 && esp_timer_get_time() >= s_wake_until_us;
    int v = s_off ? 0 : dimmed && s_cfg.dim_brightness < s_level ? s_cfg.dim_brightness : s_level;
    if (v == s_applied) {
        return;
    }
    s_applied = v;
    if (hal_display_set_light(md_light_from_level(v))) {
        s_recolour = 1;
    }
}

void display_init(const struct md_cfg *cfg)
{
    if (!s_light_lock) {
        s_light_lock = xSemaphoreCreateMutex();
    }
    s_cfg = *cfg;
    hal_display_set_rotation(cfg->rotation);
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
    hal_display_show(frame, s_cfg.fg, s_cfg.bg);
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
