#include "touch.h"

#include "board.h"
#include "display.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "md_gesture.h"

static const char *TAG = "touch";

#define POLL_MS 20

static esp_lcd_touch_handle_t s_tp;
static int s_rotation;

static void touch_task(void *arg)
{
    (void)arg;
    struct md_gesture g;
    md_gesture_init(&g);
    int down_level = -1; /* brightness when the finger came down */
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
        uint16_t x[1], y[1];
        uint8_t n = 0;
        int pressed = 0, vx = 0, vy = 0;
        if (esp_lcd_touch_read_data(s_tp) == ESP_OK &&
            esp_lcd_touch_get_coordinates(s_tp, x, y, NULL, &n, 1) && n > 0) {
            pressed = 1;
            md_view_from_panel(x[0], y[0], s_rotation, &vx, &vy);
        }
        int level = 0;
        uint64_t now = (uint64_t)(esp_timer_get_time() / 1000);
        switch (md_gesture_update(&g, pressed, vx, vy, now, display_brightness(), &level)) {
        case MD_G_TOUCH:
            ESP_LOGD(TAG, "down at panel (%d, %d), view (%d, %d)", x[0], y[0], vx, vy);
            down_level = display_brightness();
            display_wake();
            break;
        case MD_G_LEVEL:
            display_set_brightness(level);
            ESP_LOGD(TAG, "brightness %d", level);
            break;
        case MD_G_TOGGLE:
            display_toggle_backlight();
            break;
        case MD_G_NONE:
            break;
        }
        /* One log line per swipe that changed something. */
        if (!pressed && down_level >= 0) {
            if (display_brightness() != down_level) {
                ESP_LOGI(TAG, "brightness %d %%", display_brightness());
            }
            down_level = -1;
        }
    }
}

void touch_start(const struct md_cfg *cfg)
{
    s_rotation = cfg->rotation;
    if (board_touch_init(&s_tp) != ESP_OK) {
        ESP_LOGW(TAG, "no touch controller: no brightness gestures");
        return;
    }
    xTaskCreate(touch_task, "touch", 4096, NULL, 3, NULL);
}
