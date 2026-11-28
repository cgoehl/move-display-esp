/*
 * hal.h for the M5Stack Tab5: the 720x1280 MIPI-DSI panel (the picture is
 * rotated and scaled 10x, md_render), the backlight with pixel dimming
 * below 0.5 %, GT911/ST7123 touch, the SD card. Low-level bring-up is in
 * board.c (tab5.h).
 */
#include "hal.h"

#include "esp_check.h"
#include "esp_log.h"
#include "md_light.h"
#include "md_render.h"
#include "tab5.h"

static const char *TAG = "tab5";

/* The backlight is steady down to this (1/10000 of full); below it the
 * pixels dim instead (md_light_split). */
#define BACKLIGHT_MIN 50

static board_panel_t s_panel;
static int s_rotation = 180;
static int s_back = 1; /* fb[0] is shown after init */
static uint16_t s_row[MD_PANEL_W]; /* internal RAM: copied 1280 times per frame */
static volatile int s_colour = 1000; /* permille, from the light */
static esp_lcd_touch_handle_t s_tp;

const char *hal_board_name(void)
{
    return "tab5";
}

esp_err_t hal_init(void)
{
    return board_init();
}

esp_err_t hal_display_init(int rotation)
{
    s_rotation = rotation;
    ESP_RETURN_ON_ERROR(board_backlight_init(), TAG, "backlight");
    return board_panel_init(&s_panel);
}

void hal_display_set_rotation(int rotation)
{
    s_rotation = rotation;
}

void hal_display_show(const uint8_t frame[MD_FRAME_BYTES], uint32_t fg, uint32_t bg)
{
    int c = s_colour;
    board_panel_wait_back();
    md_render(frame, s_panel.fb[s_back], s_rotation, md_rgb565(md_rgb_scale(fg, c)), md_rgb565(md_rgb_scale(bg, c)),
              s_row);
    board_panel_show(&s_panel, s_back);
    s_back ^= 1;
}

int hal_display_set_light(float light)
{
    int backlight, colour;
    md_light_split(light, BACKLIGHT_MIN, &backlight, &colour);
    board_backlight_set(backlight);
    if (colour == s_colour) {
        return 0;
    }
    s_colour = colour;
    return 1;
}

int hal_touch_init(int rotation)
{
    s_rotation = rotation;
    return board_touch_init(&s_tp) == ESP_OK;
}

int hal_touch_read(float *x, float *y)
{
    uint16_t px[1], py[1];
    uint8_t n = 0;
    if (!s_tp || esp_lcd_touch_read_data(s_tp) != ESP_OK || !esp_lcd_touch_get_coordinates(s_tp, px, py, NULL, &n, 1) ||
        n == 0) {
        return 0;
    }
    int vx, vy;
    md_render_view_from_panel(px[0], py[0], s_rotation, &vx, &vy);
    /* View pixels (1280x720, y down) to the picture (1280x640, 40 px bars
     * above and below) as -1..1, y up. */
    const float pic_w = MD_SRC_W * MD_SCALE, pic_h = MD_SRC_H * MD_SCALE;
    const float left = (MD_VIEW_W - pic_w) / 2, top = (MD_VIEW_H - pic_h) / 2;
    *x = ((float)vx + 0.5f - left) * 2.0f / pic_w - 1.0f;
    *y = 1.0f - ((float)vy + 0.5f - top) * 2.0f / pic_h;
    return 1;
}

int hal_storage_read(const char *name, char *buf, size_t cap)
{
    return board_sd_read(name, buf, cap);
}

int hal_storage_write_new(const char *name, const void *data, size_t len)
{
    return board_sd_write_new(name, data, len);
}
